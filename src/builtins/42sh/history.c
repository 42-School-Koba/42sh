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
			"    Display the history list with line numbers\n"
			"    An argument of [n] lists only the last [n] entries.\n\n"

			"    Options:\n"
			"      -c        clear the history list by deleting all of the entries\n"
			"      -d offset delete the history entry at position OFFSET. Negative\n"
			"                offsets count back from the end of the history list\n\n"

			"      -a        append history commands from this session to the history file\n"
			"      -n        read all history commands not already read from the history file\n"
			"                and append them to the history list before session commands\n"
			"      -r        read the history file and overwrite the current history\n"
			"      -w        write the current history to the history file\n\n"

			"      -p        perform history expansion on each ARG and display the result\n"
			"                without storing it in the history list\n"
			"      -s        append the ARGs to the history list as a single entry\n\n"

			"    If FILENAME is given, it is used as the history file. Otherwise,\n"
			"    if HISTFILE has a value, that is used, else ~/.42sh_history.\n\n"

			"    Exit Status:\n"
			"      Returns success unless an invalid option is given or an error occurs.\n";

			if (!no_print) print(STDOUT_FILENO, NULL, P_RESET);

				if (format == HELP_SYNTAX) {
					print(STDOUT_FILENO, ft_strjoin(name, ": ",   J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(syntax, "\n", J_FREE_NONE), P_FREE_JOIN);
				}

				if (format == HELP_DESCRIPTION) {
					print(STDOUT_FILENO, ft_strjoin(name, " - ",       J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(description, "\n", J_FREE_NONE), P_FREE_JOIN);
				}

				if (format == HELP_NORMAL) {
					print(STDOUT_FILENO, ft_strjoin(name, ": ",                      J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(syntax, "\n",                    J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(msg, "\n",                       J_FREE_NONE), P_FREE_JOIN);
				}

				if (format == HELP_MANPAGE) {
					print(STDOUT_FILENO, "NAME\n",                                                 P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", name, " - ",         J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(description, "\n\n",             J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, "SYNOPSYS\n",                                             P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", syntax, "\n\n",      J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, "DESCRIPTION\n",                                          P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(msg, "\n\n",                     J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, "SEE ALSO\n    42sh(1)\n\n",                              P_JOIN);
				}

			if (!no_print) print(STDOUT_FILENO, NULL, P_PRINT);

			return (0);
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

			history_remove_last_if_added(1);

			char *line = NULL;
			for (int i = 0; i < result->argc; i++) {
				line = ft_strjoin(line, result->argv[i], J_FREE_VAL_1);
				if (i + 1 < result->argc) line = ft_strjoin(line, " ", J_FREE_VAL_1);
			}

			if (line) {
				history_add(line, 0);
				free(line);
			}

			return (0);
		}

	#pragma endregion

	#pragma region "(-p) Expansion"

		static int expansion_history(t_parse_result *result) {
			if (!result->argc) return (0);

			history_remove_last_if_added(1);

			print(STDOUT_FILENO, NULL, P_RESET);

			for (int i = 0; i < result->argc; i++) {
				char *line = ft_strdup(result->argv[i]);
				expand_history(&line, 0);
				print(STDOUT_FILENO, ft_strjoin(line, "\n", J_FREE_VAL_1), P_FREE_JOIN);
			}

			print(STDOUT_FILENO, NULL, P_PRINT);

			return (0);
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

		static int write_history(t_parse_result *result, int append) {
			const char *filename = (result->argc > 0) ? result->argv[0] : NULL;

			if (history_write(filename, append)) {
				exit_error(E_HIS_WRITABLE, 1, "history", (filename) ? (char *)filename : "", EE_FREE_NONE, EE_RETURN);
				return (1);
			}

			return (0);
		}

	#pragma endregion

	#pragma region "(-r) Read / (-n) Read New"

		static int read_history(t_parse_result *result, int append) {
			const char *filename = (result->argc > 0) ? result->argv[0] : NULL;

			if (result->argc && access(result->argv[0], R_OK)) return (1);

			if (!append) {
				if (history_read(filename)) {
					if (shell.error == E_NO_MEMORY)		exit_error(E_NO_MEMORY, 1, "history", NULL, EE_FREE_NONE, EE_RETURN);
					if (shell.error == E_HIS_NOT_FOUND)	exit_error(E_HIS_NOT_FOUND, 1, "history", (filename) ? (char *)filename : "", EE_FREE_NONE, EE_RETURN);
					if (shell.error == E_HIS_READABLE)	exit_error(E_HIS_READABLE, 1, "history", (filename) ? (char *)filename : "", EE_FREE_NONE, EE_RETURN);
					return (1);
				}
			} else {
				if (history_read_append(filename)) {
					if (shell.error == E_NO_MEMORY)		exit_error(E_NO_MEMORY, 1, "history", NULL, EE_FREE_NONE, EE_RETURN);
					if (shell.error == E_HIS_NOT_FOUND)	exit_error(E_HIS_NOT_FOUND, 1, "history", (filename) ? (char *)filename : "", EE_FREE_NONE, EE_RETURN);
					if (shell.error == E_HIS_READABLE)	exit_error(E_HIS_READABLE, 1, "history", (filename) ? (char *)filename : "", EE_FREE_NONE, EE_RETURN);
					return (1);
				}
			}

			return (0);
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
		if (has_option(result, 'c', 0))	{ history_clear();					return (free_options(result), ret); }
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
