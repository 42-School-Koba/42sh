#define _GNU_SOURCE

#pragma region "Includes"

	#include "terminal/readinput/termcaps.h"
	#include "executor/xtrace.h"
	#include "executor/executor.h"
	#include "expansion/expansion.h"
	#include "expansion/pattern.h"
	#include "executor/function.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "internal/trap.h"
	#include "utils/utils.h"

	#include <ctype.h>
	#include <errno.h>
	#include <stdlib.h>
	#include <string.h>
	#include <sys/ioctl.h>
	#include <unistd.h>
	#include <wchar.h>

#pragma endregion

#pragma region "Loop Control"

	#pragma region "Number"

		// Un entero con signo y blancos alrededor que cabe en un long, como legal_number de bash
		int executor_number(const char *text, long *number) {
			char *end = NULL;

			if (!text) return (0);
			errno = 0;
			*number = strtol(text, &end, 10);
			if (end == text || errno == ERANGE) return (0);
			while (isspace((unsigned char)*end)) end++;
			return (*end == '\0');
		}

	#pragma endregion

	#pragma region "Number Error"

		// El motivo de un número que no vale, como sh_invalidnum de bash: un 0 delante de un
		// dígito lo hace octal y 0x, hexadecimal
		const char *executor_number_error(const char *text) {
			if (text[0] == '0' && isdigit((unsigned char)text[1]))	return ("invalid octal number");
			if (text[0] == '0' && text[1] == 'x')					return ("invalid hex number");
			return ("invalid number");
		}

	#pragma endregion

	#pragma region "Throw"

		// Un argumento que no es un número en break, continue y algunos builtins más: bash
		// vuelve a la entrada principal (throw_to_top_level) con 128 sumado al código, y un
		// shell no interactivo termina
		int executor_throw_to_top(void) {
			if (shell.exit_code < 128) shell.exit_code |= 128;
			if (shell.mode == MD_INTERACTIVE)	shell.discard = DISCARD_TOP;
			else								shell.exit = 1;
			return (shell.exit_code);
		}

	#pragma endregion

	// break [n] y continue [n], como en bash: fuera de un bucle avisan (salvo en modo POSIX) y
	// acaban bien, y un número fuera de rango avisa y rompe todos los bucles de la función
	int executor_loop_control(const char *name, int argc, char **argv, int is_continue) {
		if (!shell.loop_level) {
			if (!shell.options.posix) error_print("%s: only meaningful in a `for', `while', or `until' loop", name);
			return (0);
		}

		long count = 1;
		if (argc > 0 && !executor_number(argv[0], &count)) {
			error_print("%s: %s: numeric argument required", name, argv[0]);
			return (executor_throw_to_top());
		}
		if (argc > 1) {
			error_print("%s: too many arguments", name);
			shell.discard = DISCARD_TOP;
			return (1);
		}
		if (count <= 0) {
			error_print("%s: %s: loop count out of range", name, argv[0]);
			shell.breaking = shell.loop_level;
			return (1);
		}

		if (count > shell.loop_level) count = shell.loop_level;
		if (is_continue)	shell.continuing = (int)count;
		else				shell.breaking = (int)count;
		return (0);
	}

	// Al terminar una vuelta: break consume un nivel y termina el bucle, y continue consume uno
	// y solo termina el bucle si quedan más. Devuelve 1 si el bucle termina
	static int loop_iteration_end(void) {
		if (shell.breaking) {
			shell.breaking--;
			return (1);
		}
		if (shell.continuing) {
			shell.continuing--;
			if (shell.continuing) return (1);
		}
		executor_checkpoint();
		return (executor_stopped());
	}

#pragma endregion

#pragma region "If"

	// La condición no cuenta como error. Sin rama que ejecutar, el código es 0. elif es un if
	// dentro del else, y se sigue en bucle: con miles de elif la recursión agotaría la pila
	void execute_if(const t_node *node) {
		while (1) {
			executor_ignore_errors(1);
			execute(node->branch.condition);
			executor_ignore_errors(-1);
			if (executor_stopped()) return;

			const t_node *else_body = node->branch.else_body;
			if (!shell.exit_code) {
				execute(node->branch.then_body);
				return;
			}
			if (!else_body) {
				shell.exit_code = 0;
				return;
			}
			if (else_body->type != NODE_IF || else_body->redirs) {
				execute(else_body);
				return;
			}
			node = else_body;
		}
	}

#pragma endregion

#pragma region "While"

	// while y until. El código es el de la última vuelta del cuerpo, o 0 si no se ha ejecutado
	void execute_while(const t_node *node) {
		int until = (node->type == NODE_UNTIL);
		int exit_code = 0;

		shell.loop_level++;
		while (1) {
			executor_ignore_errors(1);
			execute(node->loop.condition);
			executor_ignore_errors(-1);
			if (shell.breaking || shell.continuing) {
				if (loop_iteration_end()) break;
				continue;
			}
			if (executor_stopped()) break;
			if ((shell.exit_code == 0) == until) break;

			execute(node->loop.body);
			exit_code = shell.exit_code;
			if (loop_iteration_end()) break;
		}
		shell.loop_level--;
		if (!executor_stopped()) shell.exit_code = exit_code;
	}

#pragma endregion

#pragma region "For"

	static void release_values(void *data) {
		char ***values = data;

		array_free(*values);
		*values = NULL;
	}

	// BASH_COMMAND de un for o un select: la cabecera con las palabras como están escritas
	static char *loop_head_text(const char *keyword, const t_node *node) {
		t_text out = {0};

		text_append(&out, keyword, strlen(keyword));
		text_append(&out, node->for_loop.name, strlen(node->for_loop.name));
		text_append(&out, " in", 3);
		if (!node->for_loop.has_in) text_append(&out, " \"$@\"", 5);
		for (const t_word *word = node->for_loop.words; node->for_loop.has_in && word; word = word->next) {
			text_append_char(&out, ' ');
			text_append(&out, word->text, strlen(word->text));
		}
		return (text_take(&out));
	}

	// set -x: la cabecera de un for o un select con la lista ya expandida, en cada vuelta
	static void trace_loop_head(const char *keyword, const t_node *node, char **values, int count) {
		if (!xtrace_active()) return;

		const char	*name = node->for_loop.name;
		t_text		list = {0};

		// Sin in, bash escribe la lista tal cual
		if (!node->for_loop.has_in) text_append(&list, "\"$@\"", 4);
		for (int i = 0; node->for_loop.has_in && i < count; ++i) {
			if (i) text_append_char(&list, ' ');
			xtrace_append_word(&list, values[i]);
		}
		char *head = ft_strjoin_sep(keyword, name, " in ", J_FREE_NONE);
		char *line = ft_strjoin(head, (list.value) ? list.value : "", J_FREE_VAL_1);
		text_free(&list);
		xtrace_owned(line);
	}

	// Las palabras de in, o sin in los parámetros posicionales. Asignar a una variable de solo
	// lectura avisa y termina el bucle con 1
	void execute_for(const t_node *node) {
		char		**values = NULL;
		int			count = 0;
		int			exit_code = 0;
		t_cleanup	cleanup;

		if (node->for_loop.has_in) {
			values = expand_argv(node->for_loop.words, &count);
			if (!values) {
				shell.exit_code = expansion_status();
				return;
			}
		} else {
			count = shell.env->argc;
			values = array_clone(count, (const char **)shell.env->argv);
		}
		if (!values && count) {
			shell.exit_code = 1;
			return;
		}
		cleanup_push(&cleanup, release_values, &values);

		shell.loop_level++;
		for (int i = 0; i < count; ++i) {
			// La trampa DEBUG, antes de cada vuelta, como en bash. Si extdebug salta la vuelta,
			// el código del bucle es el de la trampa
			bash_command_set(loop_head_text("for ", node));
			int skip = trap_run_debug();
			if (executor_stopped()) break;
			if (skip) {
				exit_code = skip;
				continue;
			}
			trace_loop_head("for ", node, values, count);
			if (variable_scalar_set(shell.env, node->for_loop.name, values[i], 0, VAR_NONE, 0)) {
				// Una expresión de declare -i que falla ya está avisada
				if (shell.error == E_VAR_READONLY)			error_print("%s: readonly variable", node->for_loop.name);
				else if (shell.error != E_VAR_ARITHMETIC)	error_print("`%s': not a valid identifier", node->for_loop.name);
				exit_code = 1;
				break;
			}
			execute(node->for_loop.body);
			exit_code = shell.exit_code;
			if (loop_iteration_end()) break;
		}
		shell.loop_level--;

		cleanup_pop(&cleanup);
		array_free(values);
		if (!executor_stopped()) shell.exit_code = exit_code;
	}

#pragma endregion

#pragma region "Arithmetic"

	#pragma region "Expression"

		// Una expresión de (( )) o de for (( )): la trampa DEBUG, como en bash, y después se expande
		// como entre comillas dobles y se evalúa; sin expresión vale empty. Devuelve 0, 1 si la expresión
		// falla, -1 si falla la expansión o se ha parado la orden y 2 si extdebug la salta: entonces
		// vale 0, como en bash (la condición de un for (( )) termina el bucle)
		static int arith_command(const char *expression, int line, long empty, long *value, int spaced) {
			if (line > 0) shell.lineno = line;
			bash_command_set(arith_command_text(expression, spaced));
			int skip = trap_run_debug();
			if (executor_stopped()) return (-1);
			if (skip) {
				*value = 0;
				return (2);
			}

			*value = empty;
			if (!expression) return (0);

			// Se expande y, con set -x, se escribe ya expandida, como bash, antes de evaluarla
			char *expanded = expand_text(expression, strlen(expression), SEGMENT_ARITH, 0);
			if (!expanded) {
				shell.exit_code = expansion_status();
				return (-1);
			}
			if (xtrace_active()) {
				t_cleanup cleanup;
				cleanup_push(&cleanup, free, expanded);
				xtrace_owned(ft_strjoin_sep("(( ", expanded, " ))", J_FREE_NONE));
				cleanup_pop(&cleanup);
			}
			int failed = arith_evaluate_raw(expanded, "((", value);
			free(expanded);
			return (failed);
		}

	#pragma endregion

	#pragma region "Command"

		// (( expresión )): 0 si vale algo distinto de 0, y 1 si vale 0 o falla
		void execute_arith(const t_node *node) {
			long	value = 0;
			int		failed = arith_command(node->arith.expression, node->line, 0, &value, 1);

			if (failed < 0) return;
			if (failed == 2) shell.exit_code = 0;
			else if (failed)	shell.exit_code = arith_status();
			else		shell.exit_code = (value == 0);
		}

	#pragma endregion

	#pragma region "For"

		// for (( inicio; condición; paso )): una expresión vacía vale 1, como en bash, así sin
		// condición el bucle no termina solo. Si una falla, el bucle termina con 1. El código es
		// el de la última vuelta del cuerpo, o 0 si no se ha ejecutado
		void execute_arith_for(const t_node *node) {
			long	value = 0;
			int		exit_code = 0;
			int		line = node->line;

			int failed = arith_command(node->arith_for.init, line, 1, &value, 0);
			if (failed == 2) failed = 0;
			if (failed || executor_stopped()) {
				if (failed > 0) shell.exit_code = arith_status();
				return;
			}

			shell.loop_level++;
			while (1) {
				failed = arith_command(node->arith_for.condition, line, 1, &value, 0);
				if (failed == 2) failed = 0;
				if (failed) {
					if (failed > 0) exit_code = arith_status();
					break;
				}
				if (executor_stopped() || !value) break;

				execute(node->arith_for.body);
				exit_code = shell.exit_code;
				if (loop_iteration_end()) break;

				failed = arith_command(node->arith_for.step, line, 1, &value, 0);
				if (failed == 2) failed = 0;
				if (failed) {
					if (failed > 0) exit_code = arith_status();
					break;
				}
			}
			shell.loop_level--;
			if (!executor_stopped() || failed > 0) shell.exit_code = exit_code;
		}

	#pragma endregion

#pragma endregion

#pragma region "Select"

	#define SELECT_TAB_SIZE	8

	#pragma region "Width"

		// Columnas que ocupa un texto en el terminal, con los caracteres multibyte
		static int display_width(const char *text) {
			mbstate_t	state;
			int			width = 0;
			size_t		len = strlen(text);

			memset(&state, 0, sizeof(state));
			while (len) {
				wchar_t	wide;
				size_t	used = mbrtowc(&wide, text, len, &state);
				if (used == (size_t)-1 || used == (size_t)-2) {
					memset(&state, 0, sizeof(state));
					width++;
					text++;
					len--;
					continue;
				}
				if (!used) break;
				int columns = wcwidth(wide);
				width += (columns > 0) ? columns : 0;
				text += used;
				len -= used;
			}
			return (width);
		}

		static int number_width(int number) {
			int width = 1;

			while (number >= 10) {
				number /= 10;
				width++;
			}
			return (width);
		}

		// COLUMNS, o con checkwinsize el ancho del terminal (que pasa a LINES y COLUMNS), o 80,
		// como default_columns de bash
		static int select_columns(void) {
			const char *value = variable_scalar_get(shell.env, "COLUMNS");

			if (value && atoi(value) > 0) return (atoi(value));
			int columns = 0;
			if (shell.options.checkwinsize) {
				int tty = job_control_terminal();
				columns = terminal_size_check((tty >= 0) ? tty : STDERR_FILENO);
			}
			return ((columns > 0) ? columns : 80);
		}

	#pragma endregion

	#pragma region "Menu"

		// Como indent de bash: tabuladores mientras quepan y espacios después
		static void select_indent(int from, int to) {
			while (from < to) {
				if (to / SELECT_TAB_SIZE > from / SELECT_TAB_SIZE) {
					dprintf(STDERR_FILENO, "\t");
					from += SELECT_TAB_SIZE - from % SELECT_TAB_SIZE;
				} else {
					dprintf(STDERR_FILENO, " ");
					from++;
				}
			}
		}

		// La lista numerada por columnas, de arriba abajo, como print_select_list de bash
		static void select_menu(char **items, int count, int max_len, int index_len) {
			int columns = (max_len) ? select_columns() / max_len : 1;
			if (columns == 0) columns = 1;
			int rows = count / columns + (count % columns != 0);
			columns = count / rows + (count % rows != 0);
			if (rows == 1) {
				rows = columns;
				columns = 1;
			}

			int first_index_len = number_width(rows);
			for (int row = 0; row < rows; ++row) {
				int index = row;
				int position = 0;
				while (1) {
					int len = (position == 0) ? first_index_len : index_len;
					dprintf(STDERR_FILENO, "%*d) %s", len, index + 1, items[index]);
					int element_len = display_width(items[index]) + len + 2;
					index += rows;
					if (index >= count) break;
					select_indent(position + element_len, position + max_len);
					position += max_len;
				}
				dprintf(STDERR_FILENO, "\n");
			}
		}

	#pragma endregion

	#pragma region "Read"

		// Una línea de la entrada estándar, byte a byte para no leer de más, como read sin -r: la
		// barra quita lo especial al siguiente carácter y \ con salto de línea sigue en la otra.
		// Devuelve 0 si se ha leído una línea entera y 1 al final de la entrada o si una señal
		// corta la lectura
		static int select_read(char **line) {
			t_text	out = {0};
			int		escaped = 0;

			*line = NULL;
			while (1) {
				char c;
				ssize_t bytes = read(STDIN_FILENO, &c, 1);
				if (bytes < 0 && errno == EINTR) {
					executor_checkpoint();
					if (executor_stopped()) break;
					continue;
				}
				if (bytes <= 0) break;

				if (escaped) {
					escaped = 0;
					if (c != '\n') text_append_char(&out, c);
					continue;
				}
				if (c == '\\') {
					escaped = 1;
					continue;
				}
				if (c == '\n') {
					if (!out.len) text_append(&out, "", 0);
					*line = text_take(&out);
					return (0);
				}
				text_append_char(&out, c);
			}
			free(text_take(&out));
			return (1);
		}

	#pragma endregion

	#pragma region "Query"

		// Enseña el menú si toca y PS3, y lee la respuesta en REPLY. Una línea vacía vuelve a
		// enseñar el menú. Devuelve el elemento elegido, "" si la respuesta no es un número de la
		// lista, o NULL al final de la entrada (con un salto de línea en la salida, como bash)
		static const char *select_query(char **items, int count, int show_menu) {
			int max_len = 0;
			for (int i = 0; i < count; ++i) {
				int len = display_width(items[i]);
				if (len > max_len) max_len = len;
			}
			int index_len = number_width(count);
			max_len += index_len + 4;

			while (1) {
				if (show_menu) select_menu(items, count, max_len, index_len);
				const char *prompt = variable_scalar_get(shell.env, "PS3");
				if (!prompt) prompt = "#? ";
				dprintf(STDERR_FILENO, "%s", prompt);

				char *reply = NULL;
				if (select_read(&reply)) {
					if (!executor_stopped()) write(STDOUT_FILENO, "\n", 1);
					return (NULL);
				}
				variable_scalar_set(shell.env, "REPLY", reply, 0, VAR_NONE, 0);

				int empty = !*reply;
				long number = 0;
				int valid = executor_number(reply, &number);
				free(reply);
				if (empty) {
					show_menu = 1;
					continue;
				}
				if (!valid || number < 1 || number > count) return ("");
				return (items[number - 1]);
			}
		}

	#pragma endregion

	// select nombre [in palabras]: sin palabras no hace nada. Al final de la entrada termina
	// con 1. Tras cada vuelta, el menú solo se repite si REPLY ha quedado vacía, como en bash
	// La trampa DEBUG va una vez, antes de expandir las palabras, como en bash
	void execute_select(const t_node *node) {
		char		**values = NULL;
		int			count = 0;
		int			exit_code = 0;
		t_cleanup	cleanup;

		bash_command_set(loop_head_text("select ", node));
		int skip = trap_run_debug();
		if (executor_stopped()) return;
		if (skip) {
			shell.exit_code = 0;
			return;
		}

		if (node->for_loop.has_in) {
			values = expand_argv(node->for_loop.words, &count);
			if (!values) {
				shell.exit_code = expansion_status();
				return;
			}
		} else {
			count = shell.env->argc;
			values = array_clone(count, (const char **)shell.env->argv);
		}
		if (!count) {
			array_free(values);
			shell.exit_code = 0;
			return;
		}
		if (!values) {
			shell.exit_code = 1;
			return;
		}
		cleanup_push(&cleanup, release_values, &values);

		int show_menu = 1;
		shell.loop_level++;
		while (1) {
			trace_loop_head("select ", node, values, count);
			const char *selection = select_query(values, count, show_menu);
			if (!selection) {
				exit_code = 1;
				break;
			}
			if (variable_scalar_set(shell.env, node->for_loop.name, selection, 0, VAR_NONE, 0)) {
				if (shell.error == E_VAR_READONLY) error_print("%s: readonly variable", node->for_loop.name);
				exit_code = 1;
				break;
			}

			execute(node->for_loop.body);
			exit_code = shell.exit_code;
			if (loop_iteration_end()) break;

			const char *reply = variable_scalar_get(shell.env, "REPLY");
			show_menu = (reply && !*reply);
		}
		shell.loop_level--;

		cleanup_pop(&cleanup);
		array_free(values);
		if (!executor_stopped()) shell.exit_code = exit_code;
	}

#pragma endregion

#pragma region "Case"

	#pragma region "Match"

		// Con nocasematch y extglob, como en bash. Devuelve -1 si la expansión de un patrón falla
		static int case_matches(const t_case_item *item, const char *subject) {
			int flags = PATTERN_DEFAULT;

			if (shell.options.extglob)		flags |= PATTERN_EXTGLOB;
			if (shell.options.nocasematch)	flags |= PATTERN_CASEFOLD;

			for (const t_word *word = item->patterns; word; word = word->next) {
				char *pattern = expand_pattern(word);
				if (!pattern) return (-1);
				int matched = pattern_match(pattern, subject, flags);
				free(pattern);
				if (matched) return (1);
			}
			return (0);
		}

	#pragma endregion

	static void release_subject(void *data) {
		char **subject = data;

		free(*subject);
		*subject = NULL;
	}

	// ;; termina, ;& ejecuta el cuerpo siguiente sin comparar y ;;& sigue comparando con los
	// siguientes. Sin ningún caso que coincida, el código es 0
	void execute_case(const t_node *node) {
		int			exit_code = 0;
		t_cleanup	cleanup;

		// La trampa DEBUG va antes de expandir la palabra, como en bash
		bash_command_set(ft_strjoin_sep("case ", node->case_command.subject->text, " in", J_FREE_NONE));
		int skip = trap_run_debug();
		if (executor_stopped()) return;
		if (skip) {
			shell.exit_code = 0;
			return;
		}

		// set -x escribe la palabra como está escrita, como bash
		xtrace_text("case ", node->case_command.subject->text, " in");
		char *subject = expand_string(node->case_command.subject);
		if (!subject) {
			shell.exit_code = expansion_status();
			return;
		}
		cleanup_push(&cleanup, release_subject, &subject);

		const t_case_item *item = node->case_command.items;
		int fall_through = 0;
		while (item && !executor_stopped()) {
			int matches = 1;
			if (!fall_through) matches = case_matches(item, subject);
			if (matches < 0) {
				exit_code = expansion_status();
				break;
			}
			if (!matches) {
				item = item->next;
				continue;
			}

			exit_code = 0;
			if (item->body) {
				execute(item->body);
				exit_code = shell.exit_code;
			}
			if (item->terminator != TOKEN_SEMI_AMP && item->terminator != TOKEN_DSEMI_AMP) break;
			fall_through = (item->terminator == TOKEN_SEMI_AMP);
			item = item->next;
		}

		cleanup_pop(&cleanup);
		free(subject);
		if (!executor_stopped()) shell.exit_code = exit_code;
	}

#pragma endregion

#pragma region "Function Definition"

	// nombre () compuesto: guarda una copia del cuerpo. Falla si la función es de solo lectura
	void execute_function_definition(const t_node *node) {
		shell.exit_code = function_define(node->function.name, node->function.body, node->line);
	}

#pragma endregion
