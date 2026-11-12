#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "terminal/input.h"
	#include "terminal/readinput/history.h"
	#include "executor/executor.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	
	#include <ctype.h>
	#include <errno.h>
	#include <fcntl.h>
	#include <limits.h>
	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>
	#include <unistd.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_fc_help(int format, int no_print) {
			char *name = "fc";
			char *syntax = "fc [-e ename] [-lnr] [first] [last] or fc -s [pat=rep] [command]";
			char *description = "Display or execute commands from the history list.";
			char *msg =
			"    fc is used to list or edit and re-execute commands from the history list.\n"
			"    FIRST and LAST can be numbers specifying the range, or FIRST can be a\n"
			"    string, which means the most recent command beginning with that\n"
			"    string.\n\n"

			"    Options:\n"
			"      -e ENAME  select which editor to use.  Default is FCEDIT, then EDITOR,\n"
			"                then vi\n"
			"      -l        list lines instead of editing\n"
			"      -n        omit line numbers when listing\n"
			"      -r        reverse the order of the lines (newest listed first)\n\n"

			"    With the `fc -s [pat=rep ...] [command]' format, COMMAND is\n"
			"    re-executed after the substitution OLD=NEW is performed.\n\n"

			"    A useful alias to use with this is r='fc -s', so that typing `r cc'\n"
			"    runs the last command beginning with `cc' and typing `r' re-executes\n"
			"    the last command.\n\n"

			"    Exit Status:\n"
			"      Returns success or status of executed command; non-zero if an error occurs.\n";

			if (!no_print) print(STDOUT_FILENO, NULL, P_RESET);

			if (format == HELP_SYNTAX) {
				print(STDOUT_FILENO, ft_strjoin(name, ": ", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, ft_strjoin(syntax, "\n", 0), P_FREE_JOIN);
			}

			if (format == HELP_DESCRIPTION) {
				print(STDOUT_FILENO, ft_strjoin(name, " - ", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, ft_strjoin(description, "\n", 0), P_FREE_JOIN);
			}

			if (format == HELP_NORMAL) {
				print(STDOUT_FILENO, ft_strjoin(name, ": ", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, ft_strjoin(syntax, "\n", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, ft_strjoin(msg, "\n", 0), P_FREE_JOIN);
			}

			if (format == HELP_MANPAGE) {
				print(STDOUT_FILENO, "NAME\n", P_JOIN);
				print(STDOUT_FILENO, ft_strjoin_sep("    ", name, " - ", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, ft_strjoin(description, "\n\n", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, "SYNOPSYS\n", P_JOIN);
				print(STDOUT_FILENO, ft_strjoin_sep("    ", syntax, "\n\n", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, "DESCRIPTION\n", P_JOIN);
				print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, ft_strjoin(msg, "\n\n", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, "SEE ALSO\n    42sh(1)\n\n", P_JOIN);
			}

			if (!no_print) print(STDOUT_FILENO, NULL, P_PRINT);

			return (0);
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"fc 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "History"

	// Como en fc.def, con índices desde 0 sobre la lista del historial. Si la orden fc ya ha entrado
	// en el historial (modo interactivo), la última que cuenta es la de antes
	#define HIST_INVALID	-2
	#define HIST_NOTFOUND	-3

	typedef struct s_fc_range {
		int		count;			// entradas en el historial
		int		last;			// la última antes de la orden fc (last_hist)
		int		real_last;		// la última de verdad
		int		base;			// el número de la primera entrada (history_base)
	} t_fc_range;

	// last_hist = total - rh - añadida: rh es 1 si la orden viene del prompt, que guarda historial;
	// dentro de lo que ejecuta fc o eval no se guarda, como con SEVAL_NOHIST en bash
	static void range_init(t_fc_range *range) {
		int remember = (shell.mode == MD_INTERACTIVE && shell.options.history && !shell.indirection);
		int added = (history_entry_last_if_added() != NULL);

		range->count = (int)history_length();
		range->real_last = range->count - 1;
		range->last = range->count - remember - added;
		if (range->last > range->real_last) range->last = range->real_last;
		range->base = (int)history_histcmd() - range->count;
	}

	static const char *entry_line(int index) {
		HIST_ENTRY *entry = history_entry_position((size_t)index);
		return ((entry) ? entry->line : NULL);
	}

	// Como fc_gethnum: un número absoluto, uno negativo relativo al final, o el principio de una
	// orden, buscando hacia atrás
	static int history_number(const t_fc_range *range, const char *spec, int listing, int first) {
		int last = range->last;
		if (last < 0) return (-1);
		if (!spec) return (last);

		const char	*s = spec;
		int			sign = 1;
		if (*s == '-') {
			sign = -1;
			s++;
		}
		if (isdigit((unsigned char)*s)) {
			long n = (strlen(s) < 10) ? atol(s) : INT_MAX;
			n *= sign;
			if (n < 0) {
				n += last + 1;
				return ((n < 0) ? 0 : (int)n);
			}
			if (n == 0) {
				if (sign == -1) return ((listing) ? range->real_last : HIST_INVALID);
				return (last);
			}
			n -= range->base;
			if (n < 0) return ((first) ? 0 : last);
			if (n >= last) return (last);
			return ((int)n);
		}

		size_t len = strlen(spec);
		for (int i = last; i >= 0; --i) {
			const char *line = entry_line(i);
			if (line && !strncmp(spec, line, len)) return (i);
		}
		return (HIST_NOTFOUND);
	}

	static int range_error(int value) {
		if (value == HIST_NOTFOUND) error_print("fc: no command found");
		else						error_print("fc: history specification out of range");
		return (1);
	}

#pragma endregion

#pragma region "Execute"

	// Como fc_replhist: la entrada de la orden fc pasa a ser la orden que se ejecuta
	static void replace_entry(const char *command) {
		if (!command || !*command || !shell.options.history) return;
		history_remove_last_if_added(1);
		char *line = ft_strdup(command);
		if (line) history_add(line, 0);
		free(line);
	}

	// Las órdenes se ejecutan en el contexto de la entrada actual, como parse_and_execute
	static int run_commands(char *commands) {
		t_cleanup cleanup;
		cleanup_push(&cleanup, free, commands);
		int exit_code = run_string(commands, SOURCE_EVAL);
		cleanup_pop(&cleanup);
		free(commands);
		return (exit_code);
	}

#pragma endregion

#pragma region "Substitute (-s)"

	// fc -s [viejo=nuevo ...] [orden]: la orden (por defecto la última) con todas las apariciones
	// de cada viejo cambiadas, se escribe en stderr, ocupa el lugar de fc en el historial y se ejecuta
	static int fc_substitute(int argc, char **argv) {
		int i = 0;
		while (i < argc && strchr(argv[i], '=')) i++;

		t_fc_range range;
		range_init(&range);
		int index = history_number(&range, (i < argc) ? argv[i] : NULL, 0, 0);
		const char *line = (index >= 0) ? entry_line(index) : NULL;
		if (!line) {
			error_print("fc: no command found");
			return (1);
		}

		char *command = ft_strdup(line);
		for (int j = 0; command && j < i; ++j) {
			char	*equal = strchr(argv[j], '=');
			size_t	old_len = (size_t)(equal - argv[j]);
			if (!old_len) continue;

			// Todas las apariciones, como strsub de bash
			t_text		out = {0};
			const char	*p = command;
			while (*p) {
				if (!strncmp(p, argv[j], old_len)) {
					text_append(&out, equal + 1, strlen(equal + 1));
					p += old_len;
				} else text_append_char(&out, *p++);
			}
			free(command);
			command = (out.value) ? text_take(&out) : ft_strdup("");
		}
		if (!command) return (exit_error(E_NO_MEMORY, 1, "fc", NULL, EE_FREE_NONE, EE_RETURN));

		dprintf(STDERR_FILENO, "%s\n", command);
		replace_entry(command);
		return (run_commands(command));
	}

#pragma endregion

#pragma region "List and Edit"

	// La ruta del fichero temporal se borra también si una orden no vuelve
	static void release_file(void *data) {
		char **path = data;
		if (!*path) return;
		unlink(*path);
		free(*path);
		*path = NULL;
	}

	// Lo editado se ejecuta como fc_execute_file: con set -v, para que se vea cada línea, y cada
	// línea entra en el historial
	static int execute_file(const char *path) {
		int fd = open(path, O_RDONLY | O_CLOEXEC);
		if (fd < 0) return (error_print("fc: %s: %s", path, strerror(errno)), 1);

		t_text	text = {0};
		char	buffer[4096];
		ssize_t	bytes;
		while ((bytes = read(fd, buffer, sizeof(buffer))) > 0) text_append(&text, buffer, (size_t)bytes);
		close(fd);
		if (!text.value) return (0);

		if (shell.options.history) {
			char *copy = ft_strdup(text.value);
			char *saveptr = NULL;
			for (char *line = strtok_r(copy, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr))
				if (*line) history_add(line, 0);
			free(copy);
		}

		int verbose = shell.options.verbose;
		shell.options.verbose = 1;
		int exit_code = run_commands(text_take(&text));
		shell.options.verbose = verbose;
		return (exit_code);
	}

	// fc [-e editor] [-lnr] [primera] [última]: lista, o escribe las órdenes en un fichero, lo
	// abre con el editor (${FCEDIT:-${EDITOR:-vi}}) y ejecuta lo que quede. Como fc_builtin
	static int fc_list_edit(int argc, char **argv, int listing, int numbering, int reverse, const char *editor) {
		t_fc_range range;
		range_init(&range);
		if (range.count <= 0) return (0);

		int last = range.last;
		if (last < 0) last = 0;
		int begin = 0, end = 0;

		if (argc) {
			begin = history_number(&range, argv[0], listing, 1);
			if (argc > 1)					end = history_number(&range, argv[1], listing, 0);
			else if (begin == range.real_last)	end = (listing) ? range.real_last : begin;
			else							end = (listing) ? last : begin;
		} else if (listing) {
			end = last;
			begin = end - 15;
			if (begin < 0) begin = 0;
		} else begin = end = last;

		if (begin == HIST_INVALID || end == HIST_INVALID || begin == HIST_NOTFOUND || end == HIST_NOTFOUND)
			return (range_error((begin < -1) ? begin : end));
		if (begin < 0) begin = 0;
		if (end < 0) end = 0;

		// Sin listar, la orden fc no entra en el historial
		if (!listing && history_entry_last_if_added()) {
			history_remove_last_if_added(1);
			last = (int)history_length() - 1;
			if (end >= last)		end = last;
			else if (begin >= last)	begin = last;
		}

		if (begin > end) {
			int swap = begin;
			begin = end;
			end = swap;
			reverse = 1;
		}

		t_text out = {0};
		for (int i = (reverse) ? end : begin; (reverse) ? i >= begin : i <= end; i += (reverse) ? -1 : 1) {
			const char *line = entry_line(i);
			if (!line) continue;
			if (listing && numbering) {
				char number[32];
				snprintf(number, sizeof(number), "%d", i + range.base);
				text_append(&out, number, strlen(number));
			}
			if (listing) text_append(&out, "\t ", 2);
			text_append(&out, line, strlen(line));
			text_append_char(&out, '\n');
		}

		if (listing) {
			if (out.len) print(STDOUT_FILENO, out.value, P_RESET_PRINT);
			text_free(&out);
			return (builtin_write_check("fc", 0));
		}

		// El fichero temporal, con las órdenes
		char		*path = ft_strdup("/tmp/42sh-fc.XXXXXX");
		t_cleanup	cleanup;
		int			fd = (path) ? mkstemp(path) : -1;
		if (fd < 0) {
			error_print("fc: cannot open temp file: %s", strerror(errno));
			free(path);
			text_free(&out);
			return (1);
		}
		cleanup_push(&cleanup, release_file, &path);
		int failed = (out.len && write_all(fd, out.value, out.len));
		close(fd);
		text_free(&out);
		if (failed) {
			error_print("fc: write error: %s", strerror(errno));
			cleanup_pop(&cleanup);
			release_file(&path);
			return (1);
		}

		// El editor lo ejecuta el shell, como bash: puede llevar argumentos o ser una función
		if (!editor) editor = "${FCEDIT:-${EDITOR:-vi}}";
		char *command = ft_strjoin_sep(editor, " ", path, J_FREE_NONE);
		int exit_code = (command) ? run_commands(command) : 1;

		if (!exit_code && !shell.exit) exit_code = execute_file(path);
		else if (exit_code) exit_code = 1;
		cleanup_pop(&cleanup);
		release_file(&path);
		return (exit_code);
	}

#pragma endregion

#pragma region "FC (Fix Command)"

	static void release_options(void *data) {
		free_options(data);
	}

	int bt_fc(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",    NO_ARGUMENT, 0},
			{"version", NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "se:lnr", NULL, long_opts, "fc [-e ename] [-lnr] [first] [last] or fc -s [pat=rep] [command]", IGNORE_NUMBER);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_fc_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		// Las órdenes que ejecuta fc pueden no volver, como un exit: las opciones se apuntan
		t_cleanup	cleanup;
		cleanup_push(&cleanup, release_options, result);

		const char	*editor = get_option_value(result, 'e', 0);
		int			substitute = has_option(result, 's', 0) || (editor && !strcmp(editor, "-"));
		int			ret = 0;

		if (substitute)	ret = fc_substitute(result->argc, result->argv);
		else			ret = fc_list_edit(result->argc, result->argv, has_option(result, 'l', 0), !has_option(result, 'n', 0), has_option(result, 'r', 0), editor);

		cleanup_pop(&cleanup);
		return (free_options(result), ret);
	}

#pragma endregion
