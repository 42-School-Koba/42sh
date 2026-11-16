#pragma region "Includes"

	#include "terminal/readinput/history.h"
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_history_help(int format, int no_print) {
			char *name = "history";
			char *syntax = "history [-c] [-d offset] [n] or history -anrw [filename] or history -ps arg [arg...]";
			char *description = "Display or manipulate the history list.";
			char *msg =
				"\n"
				"Display the history list with line numbers, prefixing each modified\n"
				"entry with a `*'.  An argument of N lists only the last N entries.\n"
				"\n"
				"Options:\n"
				"  -c\tclear the history list by deleting all of the entries\n"
				"  -d offset\tdelete the history entry at position OFFSET. Negative\n"
				"\t\toffsets count back from the end of the history list\n"
				"\n"
				"  -a\tappend history lines from this session to the history file\n"
				"  -n\tread all history lines not already read from the history file\n"
				"\t\tand append them to the history list\n"
				"  -r\tread the history file and append the contents to the history\n"
				"\t\tlist\n"
				"  -w\twrite the current history to the history file\n"
				"\n"
				"  -p\tperform history expansion on each ARG and display the result\n"
				"\t\twithout storing it in the history list\n"
				"  -s\tappend the ARGs to the history list as a single entry\n"
				"\n"
				"If FILENAME is given, it is used as the history file.  Otherwise,\n"
				"if HISTFILE has a value, that is used, else ~/.bash_history.\n"
				"\n"
				"If the HISTTIMEFORMAT variable is set and not null, its value is used\n"
				"as a format string for strftime(3) to print the time stamp associated\n"
				"with each displayed history entry.  No time stamps are printed otherwise.\n"
				"\n"
				"Exit Status:\n"
				"Returns success unless an invalid option is given or an error occurs.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"history 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Internal"

	#pragma region "Print"

		static int print_history(t_parse_result *result) {
			if (!result->argc) {
				history_print(history_length(), 0);
			} else {
				if (!ft_isdigit_s(result->argv[0])) {
					exit_error(E_HIS_NUMERIC, 1, "history: ", result->argv[0], EE_FREE_NONE, EE_RETURN);
					return (1);
				} else {
					history_print(atoi(result->argv[0]), 0);
				}
			}

			return (0);
		}

	#pragma endregion

	#pragma region "(-s) Append Args"

		static int append_args(t_parse_result *result) {
			if (!result->argc) return (0);

			if (shell.options.history && !history_last_pushed()) history_remove_last_if_added(1);

			char *line = NULL;
			for (int i = 0; i < result->argc; i++) {
				line = ft_strjoin(line, result->argv[i], J_FREE_VAL_1);
				if (i + 1 < result->argc) line = ft_strjoin(line, " ", J_FREE_VAL_1);
			}

			if (line) {
				history_add(line, 0);
				history_keep_last();
				free(line);
			}

			return (0);
		}

	#pragma endregion

	#pragma region "(-p) Expansion"

		// Como expand_and_print_history de bash: cada argumento expandido en una línea; uno que
		// falla da un error y la orden devuelve 1
		static int expansion_history(t_parse_result *result) {
			int exit_code = 0;
			if (!result->argc) return (0);

			if (!history_last_pushed()) history_remove_last_if_added(1);

			print(STDOUT_FILENO, NULL, P_RESET);
			for (int i = 0; i < result->argc; i++) {
				char *line = NULL;
				// Como builtin_error, lo escrito antes sale antes que el error
				if (history_expand_line(result->argv[i], 0, &line) < 0) {
					print(STDOUT_FILENO, NULL, P_PRINT);
					print(STDOUT_FILENO, NULL, P_RESET);
					error_print("history: %s: history expansion failed", result->argv[i]);
					exit_code = 1;
				} else print(STDOUT_FILENO, ft_strjoin(line, "\n", J_FREE_NONE), P_FREE_JOIN);
				free(line);
			}
			print(STDOUT_FILENO, NULL, P_PRINT);

			return (exit_code);
		}

	#pragma endregion

	#pragma region "(-d) Delete"

		static int parse_history_range(const char *offset, size_t *start, size_t *end) {
			char *dash = strchr(offset + 1, '-');

			if (!dash)												return (1);
			*dash = '\0';
			if (!ft_isdigit_s(offset) || !ft_isdigit_s(dash + 1))	return (1);
			if (history_position_offset(atoi(offset), start))		return (1);
			if (history_position_offset(atoi(dash + 1), end))		return (1);

			return (0);
		}

		static int delete_history(t_parse_result *result) {
			const char *offset_str = get_option_value(result, 'd', 0);

			if (!offset_str) {
				exit_error(E_HIS_NUMERIC, 2, "history: ", (char *)offset_str, EE_FREE_NONE, EE_RETURN);
				return (2);
			}

			size_t start = 0, end = 0;

			if (strchr(offset_str + 1, '-')) {
				if (parse_history_range(offset_str, &start, &end)) {
					exit_error(E_HIS_RANGE, 1, "history: ", (char *)offset_str, EE_FREE_NONE, EE_RETURN);
					return (1);
				}
				history_remove_offset_range(start, end);
				return (0);
			}

			if (!ft_isdigit_s(offset_str)) {
					exit_error(E_HIS_RANGE, 1, "history: ", (char *)offset_str, EE_FREE_NONE, EE_RETURN);
					return (1);
			}

			if (history_remove_offset(atoi(offset_str))) {
				exit_error(E_HIS_RANGE, 1, "history: ", (char *)offset_str, EE_FREE_NONE, EE_RETURN);
				return (1);
			}

			return (0);
		}

	#pragma endregion

	#pragma region "(-w) Write / (-a) Append"

		// Como bash, un fichero que no se puede escribir no da mensaje, solo el 1
		// En modo restringido, un fichero con barra no vale, como en bash
		static int restricted_file(const char *filename) {
			if (!shell.restricted || !filename || !strchr(filename, '/')) return (0);
			error_print("history: %s: restricted", filename);
			return (1);
		}

		static int write_history(t_parse_result *result, int append) {
			const char *filename = (result->argc > 0) ? result->argv[0] : NULL;

			if (restricted_file(filename)) return (1);
			return (history_write(filename, append) != 0);
		}

	#pragma endregion

	#pragma region "(-r) Read / (-n) Read New"

		// Lo mismo con uno que no se puede leer
		static int read_history(t_parse_result *result, int append) {
			const char *filename = (result->argc > 0) ? result->argv[0] : NULL;

			if (restricted_file(filename)) return (1);
			if (append) return (history_read_append(filename) != 0);
			return (history_read(filename) != 0);
		}

	#pragma endregion

#pragma endregion

#pragma region "History"

	int bt_history(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",    NO_ARGUMENT, 0},
			{"version", NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "cd:pranws", NULL, long_opts, "history [-c] [-d offset] [n] or history -anrw [filename] or history -ps arg [arg...]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_history_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		int local_options = 0;
		local_options += has_option(result, 'a', 0);
		local_options += has_option(result, 'n', 0);
		local_options += has_option(result, 'r', 0);
		local_options += has_option(result, 'w', 0);

		if (local_options > 1) {
			exit_error(E_HIS_OPT_MORE, 1, "history", NULL, EE_FREE_NONE, EE_RETURN);
			return (free_options(result), 1);
		}

		int ret = 0;

		if (!result->options)			{ ret = print_history(result);		return (free_options(result), ret); }
		if (has_option(result, 'c', 0))	{ history_forget();					return (free_options(result), ret); }
		if (has_option(result, 's', 0))	{ ret = append_args(result);		return (free_options(result), ret); }
		if (has_option(result, 'p', 0))	{ ret = expansion_history(result);	return (free_options(result), ret); }
		if (has_option(result, 'd', 0))	{ ret = delete_history(result);		return (free_options(result), ret); }

		if (result->argc > 1) {
			exit_error(E_HIS_ARGS, 1, "history", NULL, EE_FREE_NONE, EE_RETURN);
			return (free_options(result), 1);
		}

		if (has_option(result, 'a', 0))	{ ret = write_history(result, 1);	return (free_options(result), ret); }
		if (has_option(result, 'w', 0))	{ ret = write_history(result, 0);	return (free_options(result), ret); }
		if (has_option(result, 'r', 0))	{ ret = read_history(result, 0);	return (free_options(result), ret); }
		if (has_option(result, 'n', 0))	{ ret = read_history(result, 1);	return (free_options(result), ret); }

		return (free_options(result), ret);
	}

#pragma endregion
