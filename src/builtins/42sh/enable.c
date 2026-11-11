#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_enable_help(int format, int no_print) {
			char *name = "enable";
			char *syntax = "enable [-a] [-nps] [name ...]";
			char *description = "Enable and disable shell builtins.";
			char *msg =
				"    Enables and disables builtin shell commands.\n"
				"    Disabling allows you to execute a disk command which has the same name as a\n"
				"    shell builtin without using a full pathname.\n\n"

				"    Options:\n"
				"      -a        print a list of builtins showing whether or not each is enabled\n"
				"      -n        disable each NAME or display a list of disabled builtins\n"
				"      -p        print the list of builtins\n"
				"      -s        print only the names of Posix `special' builtins\n\n"

				"    Without options, each NAME is enabled.\n\n"

				"    Exit Status:\n"
				"      Returns success unless NAME is not a shell builtin or an error occurs.\n";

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
				"enable 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Enable"

	int bt_enable(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "anps", NULL, long_opts, "enable [-a] [-nps] [name ...]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_enable_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());


		if (has_option(result, 'a', 0))																						return (free_options(result), builtin_print(2, 0, 1), builtin_write_check("enable", 0));
		if (has_option(result, 'n', 0) && has_option(result, 's', 0))														return (free_options(result), builtin_print(1, 1, 1), builtin_write_check("enable", 0));
		if (has_option(result, 's', 0))																						return (free_options(result), builtin_print(2, 1, 1), builtin_write_check("enable", 0));
		if ((has_option(result, 'n', 0) && (!result->argv)) || (has_option(result, 'n', 0) && has_option(result, 'p', 0)))	return (free_options(result), builtin_print(1, 0, 1), builtin_write_check("enable", 0));
		if (has_option(result, 'p', 0))																						return (free_options(result), builtin_print(0, 0, 1), builtin_write_check("enable", 0));

		int		ret = 0;
		char	*invalues = NULL;
		if (result->argv) {
			for (int i = 0; result->argv[i]; ++i) {
				t_builtin *builtin = builtin_find(result->argv[i]);
				if (builtin) {
					if (has_option(result, 'n', 0))	builtin->disabled = 1;
					else 							builtin->disabled = 0;
				} else {
					char *value = ft_strjoin_sep(": enable: ", result->argv[i], ": not a shell builtin\n", J_FREE_NONE);
					if (value) invalues = ft_strjoin_sep(invalues, error_prefix(), value, J_FREE_VAL_1_3);
					ret = 1;
				}
			}
		} else builtin_print(0, 0, 1);

		if (invalues) print(STDERR_FILENO, invalues, P_FREE_RESET_PRINT);

		return (free_options(result), builtin_write_check("enable", ret));
	}

#pragma endregion
