#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "terminal/input.h"
	#include "terminal/readinput/history.h"
	#include "terminal/readinput/prompt.h"
	#include "terminal/readinput/readinput.h"
	#include "executor/executor.h"
	#include "parser/parser.h"
	#include "internal/cleanup.h"
	#include "internal/descriptor.h"
	#include "internal/shell.h"
	#include "internal/mail.h"
	#include "utils/utils.h"

	#include <limits.h>
	#include <signal.h>
	#include <sys/stat.h>

#pragma endregion

#pragma region "Variables"

	// Como bash, el modo interactivo cuenta las líneas de toda la sesión
	static int	g_session_line = 1;
	// Ctrl+D seguidos con ignoreeof, y cuántos se ignoran (IGNOREEOF)
	static int	g_eof_count;
	static int	g_eof_limit = 10;

#pragma endregion

#pragma region "Sources"

	// El parser pide las líneas de una en una, cuando las necesita. Cada una conserva su '\n',
	// salvo la última de una cadena o de un fichero que no lo tenga. Cada fuente lleva su propio
	// contexto, así un eval dentro de un script no pisa la lectura del script

	typedef struct s_string_source {
		const char	*string;
		size_t		offset;
	} t_string_source;

	typedef struct s_file_source {
		int			fd;
		int			seekable;
		char		buffer[4096];
		size_t		start;
		size_t		end;
	} t_file_source;

	// Lo que da el editor puede traer varias líneas, de un pegado: se dan al lexer de una en una,
	// y cada una se expande en el historial al llegar a ella
	typedef struct s_interactive_source {
		int			eof;				// Ctrl+D en una línea de PS2
		char		*pending;			// lo leído que aún no se ha dado al lexer, o NULL
		size_t		offset;				// dónde empieza en pending la línea siguiente
		t_lexer		*lexer;				// el que pide las líneas, para saber en qué comillas empiezan
	} t_interactive_source;

	#pragma region "String"

		// -c, eval y fc
		static char *read_string_line(void *context) {
			t_string_source *source = context;
			if (!source->string[source->offset]) return (NULL);
			// Antes de cada línea se avisa de los trabajos, como shell_getc de bash. En modo
			// interactivo, solo antes del prompt
			if (shell.mode != MD_INTERACTIVE) jobs_notify_point();

			const char	*start = source->string + source->offset;
			const char	*newline = strchr(start, '\n');
			size_t		len = strlen(start);

			if (newline) len = (size_t)(newline - start) + 1;
			char *line = lex_alloc(len + 1);

			memcpy(line, start, len);
			line[len] = '\0';
			source->offset += len;

			return (line);
		}

	#pragma endregion

	#pragma region "File"

		// Scripts, stdin y ficheros leídos con . o source. Cada fuente tiene su búfer. Si el
		// descriptor admite lseek, lo leído de más se devuelve, y si no se lee de byte en byte,
		// como bash: así una orden que lea de la misma entrada empieza donde acaba la línea
		static char *read_file_line(void *context) {
			t_file_source	*source = context;
			t_text			line = {0};

			// Antes de cada línea se avisa de los trabajos, como shell_getc de bash. En modo
			// interactivo, solo antes del prompt
			if (shell.mode != MD_INTERACTIVE) jobs_notify_point();

			while (1) {
				if (source->start == source->end) {
					size_t	size = 1;
					if (source->seekable) size = sizeof(source->buffer);

					ssize_t bytes = read(source->fd, source->buffer, size);
					if (bytes < 0 && errno == EINTR) continue;
					if (bytes <= 0) break;
					source->start = 0;
					source->end = (size_t)bytes;
				}

				const char	*start = source->buffer + source->start;
				const char	*newline = memchr(start, '\n', source->end - source->start);
				size_t		len = source->end - source->start;

				if (newline) len = (size_t)(newline - start) + 1;
				text_append(&line, start, len);
				source->start += len;
				if (newline) break;
			}

			if (source->seekable && source->start < source->end) {
				lseek(source->fd, -(off_t)(source->end - source->start), SEEK_CUR);
				source->start = source->end;
			}
			if (!line.len) return (text_free(&line), NULL);

			// Los bytes nulos no cuentan, como en shell_getc de bash: echo a\0b da ab
			size_t kept = 0;
			for (size_t i = 0; i < line.len; ++i)
				if (line.value[i]) line.value[kept++] = line.value[i];
			line.len = kept;
			line.value[kept] = '\0';
			return (text_take(&line));
		}

	#pragma endregion

	#pragma region "Interactive"

		// readinput devuelve la línea sin '\n'. Se le añade para que el lexer vea el final de línea
		static char *with_newline(char *input) {
			size_t	len = strlen(input);
			char	*line = lex_alloc(len + 2);

			memcpy(line, input, len);
			line[len] = '\n';
			line[len + 1] = '\0';
			free(input);

			return (line);
		}

		// La línea siguiente de lo leído, sin el '\n', o NULL si no queda nada
		static char *pending_line(t_interactive_source *source) {
			if (!source->pending) return (NULL);

			char	*start = source->pending + source->offset;
			char	*newline = strchr(start, '\n');
			size_t	len = strlen(start);

			if (newline) len = newline - start;
			char *line = lex_alloc(len + 1);
			memcpy(line, start, len);
			line[len] = '\0';
			source->offset += len + 1;

			if (!newline) {
				free(source->pending);
				source->pending = NULL;
				source->offset = 0;
			}
			return (line);
		}

		// Expansión del historial de una línea, como pre_process_line de bash: cuando el lexer
		// llega a ella, después de ejecutar las órdenes anteriores. Una línea que empieza dentro de
		// comillas simples no se expande hasta cerrarlas, y la de un heredoc no se expande.
		// Devuelve NULL si la línea se descarta: el evento no existe (con histreedit se edita otra
		// vez), o con histverify, que deja la expansión para editarla en el siguiente prompt
		static char *history_line(char *line, const t_lexer *lexer) {
			int quote = 0;

			if (!shell.options.history || !shell.options.histexpand) return (line);
			if (lexer && lexer->reading_heredoc) return (line);
			if (lexer) quote = lexer->quote;

			char	*expanded = NULL;
			int		result = history_expand_line(line, quote, &expanded);

			if (result == 0) {
				free(expanded);
				return (line);
			}
			// Un error se avisa y, con histreedit, la línea vuelve para editarla
			if (result < 0) {
				error_print("%s", expanded);
				free(expanded);
				if (shell.options.histreedit)	readinput_reedit(line);
				else							free(line);
				return (NULL);
			}
			free(line);
			// Con :p, la expansión se muestra y entra en el historial sin ejecutarse
			if (result == 2) {
				dprintf(STDERR_FILENO, "%s\n", expanded);
				if (*expanded) history_add(expanded, 0);
				free(expanded);
				return (NULL);
			}
			if (shell.options.histverify) {
				readinput_reedit(expanded);
				return (NULL);
			}
			dprintf(STDERR_FILENO, "%s\n", expanded);
			return (expanded);
		}

		// La línea siguiente para el lexer, ya expandida y con su '\n', o NULL si no queda nada leído
		static char *next_line(t_interactive_source *source) {
			char *line = pending_line(source);

			while (line) {
				line = history_line(line, source->lexer);
				if (line) return (with_newline(line));
				line = pending_line(source);
			}
			return (NULL);
		}

		// Líneas de continuación: las que quedan de un pegado y después las de PS2. Ctrl+C y
		// Ctrl+D terminan la entrada
		static char *read_interactive_line(void *context) {
			t_interactive_source *source = context;

			while (1) {
				char *line = next_line(source);
				if (line) return (line);

				prompt_update(PS2);
				char *input = readinput(prompt_PS2);

				if (terminal.signal == SIGINT || terminal.timed_out) {
					free(input);
					return (NULL);
				}
				if (!input) {
					source->eof = 1;
					return (NULL);
				}
				source->pending = input;
				source->offset = 0;
			}
		}

		static void release_source(void *data) {
			t_interactive_source *source = data;

			free(source->pending);
			source->pending = NULL;
		}

	#pragma endregion

#pragma endregion

#pragma region "History"

	#pragma region "Entry"

		// La entrada de la orden que se acaba de leer. Tras un error lleva la línea entera
		// Sin cmdhist, cada línea es una entrada, como en bash: la primera pasa por HISTCONTROL e
		// HISTIGNORE, y las siguientes entran sin más si ha entrado la primera
		static void add_history_entry(t_parser *parser, t_text *entry, int finish_line) {
			if (finish_line) lex_history_finish_line(&parser->lexer);
			lex_history_reset(&parser->lexer);

			char *line = text_take(entry);
			if (!line || !shell.options.history) return (free(line));
			if (shell.options.cmdhist) {
				history_add(line, 0);
				return (free(line));
			}

			char	*rest = line;
			char	*newline = strchr(rest, '\n');
			if (newline) *newline = '\0';
			int		saved = !history_add(rest, 0);
			while (newline && saved) {
				rest = newline + 1;
				newline = strchr(rest, '\n');
				if (newline) *newline = '\0';
				history_add(rest, 1);
			}
			free(line);
		}

		static void release_entry(void *data) {
			text_free(data);
		}

	#pragma endregion

	#pragma region "Main Input"

		// -c, un script o stdin con set -o history, como shell_getc de bash: con set -H, cada
		// línea se expande al leerla, como en modo interactivo, y una que falla se avisa y se
		// descarta. No se muestra para editarla: con histverify, la expansión solo se descarta
		typedef struct s_history_source {
			t_read_line	read_line;
			void		*context;
			t_lexer		*lexer;
		} t_history_source;

		static int	g_main_input;		// la siguiente fuente es la entrada principal

		static char *read_history_line(void *context) {
			t_history_source *source = context;

			while (1) {
				char *line = source->read_line(source->context);
				if (!line || !shell.options.history || !shell.options.histexpand) return (line);
				if (source->lexer && source->lexer->reading_heredoc) return (line);

				size_t	len = strlen(line);
				int		newline = (len && line[len - 1] == '\n');
				int		quote = 0;
				if (newline) line[len - 1] = '\0';
				if (source->lexer) quote = source->lexer->quote;

				char	*expanded = NULL;
				int		result = history_expand_line(line, quote, &expanded);
				if (!result) {
					free(expanded);
					if (newline) line[len - 1] = '\n';
					return (line);
				}
				free(line);
				if (result < 0) {
					int outer = shell.lineno;
					shell.lineno = 1;
					if (source->lexer) shell.lineno = source->lexer->line;
					error_print("%s", expanded);
					shell.lineno = outer;
				} else if (result == 2) {
					dprintf(STDERR_FILENO, "%s\n", expanded);
					if (*expanded) history_add(expanded, 0);
				} else if (!shell.options.histverify) {
					dprintf(STDERR_FILENO, "%s\n", expanded);
					if (!newline) return (expanded);
					return (with_newline(expanded));
				}
				free(expanded);
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "Run"

	#pragma region "Node"

		// Con -n o set -n solo se analiza, como en bash. En modo interactivo, set -n no hace nada
		static void run_node(const t_node *node) {
			if (!node) return;

			shell.lineno = node->line;
			if (getenv("SH42_DEBUG_AST")) node_dump(node);
			if (shell.options.noexec) return;
			execute(node);
			executor_checkpoint();

			// Un error que descarta la orden, como una asignación a una variable de solo lectura,
			// corta hasta aquí: la siguiente se ejecuta, también dentro de un eval o de un .
			if (shell.discard == DISCARD_COMMAND || shell.discard == DISCARD_ASSIGN) {
				shell.exit_code = 1;
				if (shell.discard == DISCARD_ASSIGN && !shell.discard_in_text) shell.exit_code = 2;
				shell.discard = DISCARD_NONE;
			}
		}

	#pragma endregion

	#pragma region "Commands"

		// Analiza y ejecuta las órdenes de una en una, como bash: un alias definido en una línea vale
		// desde la siguiente, y un error de sintaxis deja ejecutadas las órdenes anteriores
		static int run_commands(t_parser *parser) {
			int count = 0;

			while (!shell.exit) {
				t_node			*node = NULL;
				t_parse_status	status = parser_next(parser, &node);

				// En la entrada principal, cada orden entra en el historial al leerla
				if (parser->lexer.history) add_history_entry(parser, parser->lexer.history, status == PARSE_ERROR);

				if (status == PARSE_ERROR)	shell.exit_code = 2;
				if (status == PARSE_ERROR)	count++;
				// En modo POSIX, un error de sintaxis en eval termina un shell no interactivo
				if (status == PARSE_ERROR && parser->source == SOURCE_EVAL) shell.builtin_failed = 1;
				if (status != PARSE_OK)		return (count);
				if (node) count++;
				run_node(node);

				// set -t: sale tras la primera orden, como bash, en un script o en la entrada
				// estándar, no en -c, eval ni .
				int main_input = (!parser->outer && (parser->source == SOURCE_FILE || parser->source == SOURCE_STDIN));
				if (shell.options.onecmd && main_input) shell.exit = 1;

				// shift 1 2 o exit 1 2 vuelven a la entrada principal: dejan un eval o un . a medias,
				// y terminan la cadena de -c, salvo con -i. En un script se sigue con la orden siguiente
				if (shell.discard == DISCARD_TOP) {
					shell.exit_code = 1;
					if (parser->outer || (parser->source == SOURCE_ARGUMENT && !shell.interactive)) return (count);
					shell.discard = DISCARD_NONE;
				}

				// break, continue y return salen del eval o del . hacia el bucle, la función o el .
				// que los espera. En la entrada principal no queda nadie que los espere
				if (shell.breaking || shell.continuing || shell.returning) {
					if (parser->outer) return (count);
					shell.breaking = shell.continuing = shell.returning = 0;
				}
			}
			return (count);
		}

	#pragma endregion

	#pragma region "Pretty Print"

		// --pretty-print, como pretty_print_loop de bash: cada orden del script se escribe como
		// la escribe bash (en modo POSIX), sin ejecutarla. Las líneas vacías seguidas dan una sola
		// línea vacía, y el final otra si la anterior no lo era. Un error de sintaxis termina con 1
		static int pretty_print_commands(t_parser *parser) {
			int last_was_newline = 0;

			while (1) {
				t_node			*node = NULL;
				int				expected = parser->lexer.line;
				t_parse_status	status = parser_next(parser, &node);

				if (status == PARSE_ERROR) {
					shell.exit_code = 1;
					return (1);
				}
				// Las líneas vacías o con solo un comentario, y el final, son una orden vacía
				if ((status != PARSE_OK || !node || node->line > expected) && !last_was_newline) {
					printf("\n");
					last_was_newline = 1;
				}
				if (status != PARSE_OK) break;
				if (!node) continue;

				int posix = shell.options.posix;
				shell.options.posix = 1;
				char *text = node_text(node);
				shell.options.posix = posix;
				printf("%s\n", text);
				free(text);
				last_was_newline = 0;
			}
			fflush(stdout);
			shell.exit_code = 0;
			return (1);
		}

	#pragma endregion

	#pragma region "Source"

		// Lee y ejecuta toda una fuente. Las líneas empiezan a contar en first_line: en un eval,
		// la línea de la orden que lo llama
		// Devuelve cuántas órdenes se han ejecutado, contando un error de sintaxis
		static int run_source(t_read_line read_line, void *context, t_input_source source, const char *filename, int first_line) {
			t_parser			parser;
			int					outer_line = shell.lineno;
			int					count = 0;
			int					main_input = g_main_input;
			t_history_source	history = { read_line, context, NULL };
			t_text				entry = {0};
			t_cleanup			entry_cleanup;

			// La entrada principal pasa por el historial: eval, . y las sustituciones no
			g_main_input = 0;
			if (main_input) {
				read_line = read_history_line;
				context = &history;
				cleanup_push(&entry_cleanup, release_entry, &entry);
			}

			parser_init(&parser, read_line(context), read_line, context, source, filename);
			parser.lexer.line = first_line;
			if (main_input) {
				history.lexer = &parser.lexer;
				parser.lexer.history = &entry;
			}

			// set -v escribe lo que se lee, salvo el texto de una sustitución, como bash
			parser.lexer.echo_input = (source != SOURCE_SUBSTITUTION);
			if (parser.lexer.input) lex_echo_line(&parser.lexer, parser.lexer.input->value);

			// Un descarte lo recoge el script o la entrada estándar, o el texto de -c, eval, . o
			// una sustitución, que deja otro código (DISCARD_ASSIGN)
			int in_text = shell.discard_in_text;
			shell.discard_in_text = (parser.outer || (source != SOURCE_FILE && source != SOURCE_STDIN));

			if (getenv("SH42_DEBUG_TOKENS"))					shell.exit_code = parser_dump_tokens(&parser);
			else if (main_input && shell.startup.pretty_print)	count = pretty_print_commands(&parser);
			else												count = run_commands(&parser);
			shell.discard_in_text = in_text;

			parser_free(&parser);
			if (main_input) {
				cleanup_pop(&entry_cleanup);
				text_free(&entry);
			}
			shell.lineno = outer_line;
			return (count);
		}

	#pragma endregion

	#pragma region "String"

		// Punto de entrada de -c, eval y fc. Devuelve el código de salida de la última orden
		int run_string(const char *text, t_input_source source) {
			if (!text) return (1);

			t_string_source	string_source = { text, 0 };
			int				first_line = 1;

			// $? sigue siendo el de antes hasta la primera orden: false; eval 'echo $?' da 1. Sin
			// ninguna orden, el código es 0
			if ((source == SOURCE_EVAL || source == SOURCE_SUBSTITUTION) && shell.lineno > 0) first_line = shell.lineno;

			// Un eval o una sustitución es un nivel más para set -x, como en bash
			int nested = (source == SOURCE_EVAL || source == SOURCE_SUBSTITUTION);
			shell.indirection += nested;
			if (!run_source(read_string_line, &string_source, source, NULL, first_line) && !shell.exit) shell.exit_code = 0;
			shell.indirection -= nested;
			return (shell.exit_code);
		}

	#pragma endregion

	#pragma region "First Command"

		// Analiza solo la primera orden de un texto y devuelve una copia, sin ejecutar nada. La
		// usa la importación de funciones del entorno, como el SEVAL_ONECMD de bash. Los errores
		// de sintaxis llevan delante el nombre dado. NULL si hay un error o no hay orden
		t_node *parse_first_command(const char *text, const char *name, int first_line) {
			t_string_source	string_source = { text, 0 };
			t_parser		parser;
			t_node			*node = NULL;

			parser_init(&parser, read_string_line(&string_source), read_string_line, &string_source, SOURCE_FILE, name);
			parser.lexer.line = first_line;
			t_parse_status status = parser_next(&parser, &node);

			t_node *copy = NULL;
			if (status == PARSE_OK && node) copy = node_clone(node);
			parser_free(&parser);
			return (copy);
		}

	#pragma endregion

	#pragma region "Only Command"

		// Una copia de la orden si el texto tiene exactamente una, sin ejecutar nada. La usa
		// $(<fichero), que solo vale si no hay más órdenes. NULL si no
		t_node *parse_only_command(const char *text) {
			t_string_source	string_source = { text, 0 };
			t_parser		parser;
			t_node			*node = NULL;
			t_node			*copy = NULL;
			int				count = 0;

			parser_init(&parser, read_string_line(&string_source), read_string_line, &string_source, SOURCE_EVAL, NULL);
			while (count < 2) {
				t_parse_status status = parser_next(&parser, &node);
				if (status != PARSE_OK) {
					if (status == PARSE_ERROR) count = 2;
					break;
				}
				if (!node) continue;
				if (!count++) copy = node_clone(node);
			}
			parser_free(&parser);

			if (count == 1) return (copy);
			node_free(copy);
			return (NULL);
		}

	#pragma endregion

	#pragma region "File"

		// Un script con un byte nulo antes del primer salto de línea en sus primeros 80 bytes es
		// un binario, como check_binary_file de bash. Solo si se puede volver al principio
		static int script_is_binary(int fd) {
			char	sample[80];
			ssize_t	len = read(fd, sample, sizeof(sample));

			lseek(fd, 0, SEEK_SET);
			for (ssize_t i = 0; i < len; ++i) {
				if (sample[i] == '\n') return (0);
				if (!sample[i]) return (1);
			}
			return (0);
		}

		// Punto de entrada de los scripts y de stdin, con path a NULL. Devuelve el código de
		// salida de la última orden, o -1 con errno si no se puede abrir: ENOEXEC si es un binario
		// La fuente va en la pila de C: un hijo que sale en mitad del fichero no tiene nada que
		// liberar. El descriptor del fichero se aparta lo más alto posible, al 255 como bash, para
		// que exec 3>f no pise la fuente, y va al registro de internos: se cierra en execve o al salir
		int run_file(const char *path, t_input_source source) {
			t_file_source	file_source;
			t_fd_guard		guard;
			struct stat		info;

			memset(&file_source, 0, sizeof(file_source));
			file_source.fd = STDIN_FILENO;
			if (path) file_source.fd = open(path, O_RDONLY | O_CLOEXEC);
			if (file_source.fd < 0) return (-1);
			if (path && !fstat(file_source.fd, &info) && S_ISDIR(info.st_mode)) {
				close(file_source.fd);
				errno = EISDIR;
				return (-1);
			}
			file_source.seekable = (lseek(file_source.fd, 0, SEEK_CUR) != -1);
			if (path && file_source.seekable && script_is_binary(file_source.fd)) {
				close(file_source.fd);
				errno = ENOEXEC;
				return (-1);
			}
			if (path) {
				file_source.fd = fd_move_high(file_source.fd);
				fd_guard_push(&guard, &file_source.fd);
			}

			if (!run_source(read_file_line, &file_source, source, path, 1) && !shell.exit) shell.exit_code = 0;

			if (path) {
				fd_guard_pop(&guard);
				close(file_source.fd);
			}
			return (shell.exit_code);
		}

	#pragma endregion

	#pragma region "Sourced"

		// Todo el contenido del fichero, sin los bytes nulos, como _evalfile de bash. NULL con
		// errno si no se puede leer
		static char *read_whole_file(const char *path) {
			int fd = open(path, O_RDONLY | O_CLOEXEC);
			if (fd < 0) return (NULL);

			struct stat info;
			if (!fstat(fd, &info) && S_ISDIR(info.st_mode)) {
				close(fd);
				errno = EISDIR;
				return (NULL);
			}

			t_text	text = {0};
			char	buffer[65536];
			ssize_t	bytes;

			while ((bytes = read(fd, buffer, sizeof(buffer))) != 0) {
				if (bytes < 0 && errno == EINTR) continue;
				if (bytes < 0) {
					int error = errno;
					close(fd);
					text_free(&text);
					errno = error;
					return (NULL);
				}
				text_append(&text, buffer, (size_t)bytes);
			}
			close(fd);

			if (!text.value) return (ft_strdup(""));

			size_t kept = 0;
			for (size_t i = 0; i < text.len; ++i)
				if (text.value[i]) text.value[kept++] = text.value[i];
			text.value[kept] = '\0';
			return (text.value);
		}

		// . y source: el fichero se lee entero antes de ejecutarlo, como en bash. No queda abierto
		// mientras se ejecuta, y lo que se le añada entretanto no cuenta. Devuelve -1 con errno si
		// no se puede leer
		int run_sourced(const char *path) {
			char *text = read_whole_file(path);
			if (!text) return (-1);

			// Una orden del fichero puede no volver, como un exit
			t_cleanup cleanup;
			cleanup_push(&cleanup, free, text);

			t_string_source string_source = { text, 0 };
			shell.indirection++;
			if (!run_source(read_string_line, &string_source, SOURCE_FILE, path, 1) && !shell.exit) shell.exit_code = 0;
			shell.indirection--;

			cleanup_pop(&cleanup);
			free(text);
			return (shell.exit_code);
		}

	#pragma endregion

#pragma endregion

#pragma region "No Interactive"

	// -c, un script o stdin
	int no_interactive_input(char *value) {
		g_main_input = 1;
		if (shell.mode == MD_ARGUMENT)	return (run_string(value, SOURCE_ARGUMENT), 0);
		if (shell.mode == MD_STDIN)		return (run_file(NULL, SOURCE_STDIN), 0);

		if (run_file(value, SOURCE_FILE) == -1) {
			int error = errno;
			if (error == EISDIR)		dprintf(2, "%s: %s: Is a directory\n", value, value);
			else if (error == ENOEXEC)	dprintf(2, "%s: %s: cannot execute binary file\n", value, value);
			else						dprintf(2, "%s: %s: %s\n", shell.name, value, strerror(error));
			shell.exit_code = 127;
			if (error == EISDIR || error == EACCES || error == ENOEXEC) shell.exit_code = 126;
		}
		return (0);
	}

#pragma endregion

#pragma region "Interactive"

	#pragma region "End Of File"

		// Ctrl+D: bash sale, salvo con ignoreeof, que avisa hasta el décimo seguido. Si el terminal
		// se ha cerrado, se sale siempre. Devuelve 1 si hay que salir
		// TMOUT mayor que 0 da ese plazo para leer cada orden, con sus líneas de continuación,
		// como el alarm de read_command de bash
		static void tmout_arm(void) {
			const char	*value = variable_scalar_get(shell.env, "TMOUT");
			long		seconds = (value) ? strtol(value, NULL, 10) : 0;

			if (seconds > 100000000) seconds = 100000000;
			key_deadline_set((int)seconds);
		}

		// Ha vencido: como alrm_catcher de bash, el aviso va a la salida estándar y el shell sale
		// con el último código
		static int tmout_expired(void) {
			const char *message = "\atimed out waiting for input: auto-logout\n";

			key_deadline_set(0);
			terminal.timed_out = 0;
			write(STDOUT_FILENO, message, strlen(message));
			return (1);
		}

		static void release_commands(void *data) {
			array_free(data);
		}

		// PROMPT_COMMAND, o cada elemento si es un array, antes de PS1, como execute_variable_command
		// de bash: $? y $_ no cambian
		static void prompt_command(void) {
			t_var *var = variable_get(shell.env, "PROMPT_COMMAND", 1);
			shell.error = 0;
			if (!var) return;

			// Se copian antes: las órdenes pueden cambiar la variable
			char	**commands = NULL;
			int		count = 0;
			if (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) {
				t_var **elements = NULL;
				count = variable_elements(var, &elements);
				commands = calloc((count > 0) ? count + 1 : 1, sizeof(char *));
				for (int i = 0; commands && i < count; ++i) commands[i] = ft_strdup(elements[i]->data.scalar ? elements[i]->data.scalar : "");
				free(elements);
			} else if (var->data.scalar) {
				count = 1;
				commands = calloc(2, sizeof(char *));
				if (commands) commands[0] = ft_strdup(var->data.scalar);
			}
			if (!commands) return;

			int		exit_code = shell.exit_code;
			char	*last = ft_strdup(variable_scalar_get(shell.env, "_"));
			t_cleanup cleanup_commands, cleanup_last;
			cleanup_push(&cleanup_commands, release_commands, commands);
			cleanup_push(&cleanup_last, free, last);

			for (int i = 0; i < count && !shell.exit; ++i)
				if (commands[i]) run_string(commands[i], SOURCE_EVAL);

			if (last) variable_scalar_set(shell.env, "_", last, 0, VAR_NONE, 0);
			shell.error = 0;
			shell.exit_code = exit_code;
			cleanup_pop(&cleanup_last);
			cleanup_pop(&cleanup_commands);
			free(last);
			array_free(commands);
		}

		// En el terminal de emacs (eterm), el directorio actual antes de cada prompt, como
		// send_pwd_to_eterm de bash
		static void eterm_directory(void) {
			if (shell.under_emacs != 2) return;

			const char	*pwd = variable_scalar_get(shell.env, "PWD");
			char		*current = NULL;
			shell.error = 0;
			if (!pwd) pwd = current = getcwd(NULL, 0);
			if (!pwd) pwd = "";
			dprintf(STDERR_FILENO, "\032/%s\n", pwd);
			free(current);
		}

		// PS0, después de leer cada orden y antes de ejecutarla, por la salida de errores
		static void prompt_ps0(void) {
			char *ps0 = prompt_expand("PS0", 0);
			if (ps0 && *ps0) write(STDERR_FILENO, ps0, strlen(ps0));
			free(ps0);
		}

		// IGNOREEOF o ignoreeof ha cambiado, como sv_ignoreeof de bash: con valor, ignoreeof se
		// activa y el valor es cuántos Ctrl+D se ignoran (10 si no es un número); sin ella, se
		// desactiva. Se mira la que queda visible, que tras unset puede ser la de fuera
		void ignoreeof_variable_changed(const char *name) {
			t_var		*var = variable_get(shell.env, name, 1);
			const char	*value = NULL;

			// Un array cuenta como activada, con el límite de 10, como en bash
			shell.error = 0;
			if (var && (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)))	value = "";
			else if (var)											value = var->data.scalar;

			g_eof_count = 0;
			shell.options.ignoreeof = (value != NULL);
			if (!value) return;
			g_eof_limit = 10;
			if (!*value || strspn(value, "0123456789") != strlen(value)) return;
			long limit = strtol(value, NULL, 10);
			g_eof_limit = INT_MAX;
			if (limit < INT_MAX) g_eof_limit = (int)limit;
		}

		// set -o ignoreeof pone IGNOREEOF a 10 y set +o la quita, como set_ignoreeof de bash.
		// La variable decide al final: una de solo lectura se queda como estaba
		void ignoreeof_option(int value) {
			variable_unset(shell.env, "ignoreeof", 0);
			if (value)	variable_scalar_set(shell.env, "IGNOREEOF", "10", 0, VAR_NONE, 0);
			else		variable_unset(shell.env, "IGNOREEOF", 0);
			shell.error = 0;
			ignoreeof_variable_changed("IGNOREEOF");
		}

		// Tras las opciones de arranque. bash las aplica antes de leer el entorno, así que
		// IGNOREEOF e ignoreeof vuelven a tomar el valor del entorno, sin cambiar la opción. En
		// modo interactivo, la del entorno (IGNOREEOF, o si no ignoreeof) decide, como
		// initialize_shell_variables de bash
		void ignoreeof_import(const char **envp) {
			const char	*names[] = { "IGNOREEOF", "ignoreeof" };
			int			imported[2] = {0};

			for (int i = 0; envp && envp[i]; ++i) {
				for (int j = 0; j < 2; ++j) {
					size_t len = strlen(names[j]);
					if (strncmp(envp[i], names[j], len) || envp[i][len] != '=') continue;
					const char *entry[] = { envp[i], NULL };
					variable_from_array(shell.env, entry);
					imported[j] = 1;
				}
			}
			shell.error = 0;
			if (!shell.interactive) return;
			for (int j = 0; j < 2; ++j) {
				if (!imported[j]) continue;
				ignoreeof_variable_changed(names[j]);
				return;
			}
		}

		static int end_of_file(void) {
			const char *word = "exit";
			if (shell.login_shell) word = "logout";

			// SIGHUP: el terminal se ha cerrado
			if (terminal.pending_hangup) shell_hangup();
			shell.command_count++;
			if (!terminal.input_closed && jobs_block_exit()) return (0);

			if (shell.options.ignoreeof && !terminal.input_closed && g_eof_count < g_eof_limit) {
				g_eof_count++;
				dprintf(2, "Use \"%s\" to leave the shell.\n", word);
				return (0);
			}

			dprintf(2, "%s\n", word);
			startup_logout(shell.exit_code);
			return (1);
		}

	#pragma endregion

	#pragma region "Input"

		// Analiza y ejecuta las órdenes que empiezan en line, que pasa a ser del parser. Como en
		// bash, cada orden entra en el historial al terminar de leerla, antes de ejecutarla, y las
		// líneas siguientes de un pegado se dan al lexer cuando hacen falta, sin pedir más líneas
		// mientras quede texto
		static t_parse_status run_interactive(t_interactive_source *source, t_text *entry, char *line, int *first) {
			t_parser		parser;
			t_node			*node = NULL;
			t_parse_status	status;

			parser_init(&parser, line, read_interactive_line, source, SOURCE_INTERACTIVE, NULL);
			parser.lexer.line = g_session_line;
			parser.lexer.history = entry;
			parser.lexer.echo_input = 1;
			source->lexer = &parser.lexer;
			if (parser.lexer.input) lex_echo_line(&parser.lexer, parser.lexer.input->value);

			while (1) {
				// Cada orden tiene su plazo; la primera, desde el prompt
				if (!*first) tmout_arm();
				*first = 0;
				status = parser_next(&parser, &node);
				key_deadline_set(0);
				if (terminal.timed_out) break;
				add_history_entry(&parser, entry, status == PARSE_ERROR);
				if (status != PARSE_OK) break;

				prompt_ps0();
				run_node(node);
				shell.command_number++;
				if (shell.options.onecmd) shell.exit = 1;
				if (shell.discard == DISCARD_TOP) {
					shell.discard = DISCARD_NONE;
					shell.exit_code = 1;
				}
				// Ctrl+C mató el trabajo en primer plano: el resto de la línea no se ejecuta
				if (shell.exit || shell.interrupted) break;
				if (!parser_has_input(&parser)) {
					char *next = next_line(source);
					if (!next) break;
					lex_append_line(&parser.lexer, next);
				}
			}

			// La línea cortada con Ctrl+C también cuenta
			g_session_line = parser.lexer.line + (terminal.signal == SIGINT);
			source->lexer = NULL;
			parser_free(&parser);
			return (status);
		}

		// Lee una entrada con PS1 y ejecuta sus órdenes. Devuelve 1 si hay que salir
		int interactive_input(void) {
			// Los avisos de los trabajos en segundo plano van antes del prompt
			jobs_reap();
			jobs_notify();
			prompt_command();
			if (shell.exit) return (1);
			eterm_directory();
			mail_check();
			prompt_update(PS1);
			tmout_arm();
			char *input = readinput(prompt_PS1);
			if (!input && terminal.timed_out) return (tmout_expired());
			if (!input) {
				key_deadline_set(0);
				return (end_of_file());
			}

			g_eof_count = 0;
			if (ft_isspace_s(input)) {
				free(input);
				g_session_line++;
				return (0);
			}

			t_interactive_source	source = {0};
			t_text					entry = {0};
			t_cleanup				entry_cleanup, source_cleanup;
			t_parse_status			status = PARSE_OK;
			int						first = 1;

			// La entrada del historial y lo que queda del pegado viven mientras se ejecutan las órdenes
			source.pending = input;
			cleanup_push(&entry_cleanup, release_entry, &entry);
			cleanup_push(&source_cleanup, release_source, &source);

			// Un error de sintaxis descarta el resto de la línea, y también Ctrl+C si mata el trabajo
			// en primer plano. Como en bash, un pegado sigue con la línea siguiente
			int ran = 0;
			while (!shell.exit && !terminal.timed_out) {
				char *line = next_line(&source);
				if (!line) break;
				if (ran && status == PARSE_ERROR) shell.exit_code = 2;
				status = run_interactive(&source, &entry, line, &first);
				ran = 1;
				if (shell.interrupted) {
					shell.interrupted = 0;
					shell.exit_code = 128 + SIGINT;
					continue;
				}
				if (status != PARSE_ERROR) break;
			}

			// Una línea descartada por la expansión del historial también cuenta
			if (!ran) g_session_line++;
			cleanup_pop(&source_cleanup);
			release_source(&source);
			cleanup_pop(&entry_cleanup);
			text_free(&entry);
			if (terminal.timed_out) return (tmout_expired());
			if (status != PARSE_ERROR) return (0);
			shell.exit_code = 2;
			if (terminal.signal == SIGINT)	shell.exit_code = 128 + SIGINT;
			if (source.eof)					return (end_of_file());
			return (0);
		}

	#pragma endregion

#pragma endregion
