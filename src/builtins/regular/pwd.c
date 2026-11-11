#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_pwd_help(int format, int no_print) {
			char *name = "pwd";
			char *syntax = "pwd: pwd [-LP]";
			char *description = "Print the name of the current working directory.";
			char *msg =
				"    opts:\n"
				"      -L        print the value of $PWD if it names the current working\n"
				"                directory\n"
				"      -P        print the physical directory, without any symbolic links\n\n"

				"    By default, `pwd' behaves as if `-L' were specified.\n\n"

				"    Exit Status:\n"
				"      Returns 0 unless an invalid option is given or the current directory\n"
				"      cannot be read.\n";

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
				"pwd 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Pwd"

	int bt_pwd(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "LP", NULL, long_opts, "pwd [-LP]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_pwd_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());


		// Manda la última de -L y -P
		int physical = shell.options.physical;
		for (t_opt_value *option = result->options; option; option = option->next) {
			if (option->opt == 'P') physical = 1;
			if (option->opt == 'L') physical = 0;
		}
		free_options(result);

		// Como pwd_builtin de bash: si la ruta física no se puede sacar del directorio lógico
		// (el directorio se ha borrado o movido), se pregunta a getcwd y se toma como el nuevo
		char *directory = NULL;
		if (shell.dirs.cwd && physical) directory = physical_path(shell.dirs.cwd);
		else if (shell.dirs.cwd) directory = ft_strdup(shell.dirs.cwd);

		if (!directory) {
			directory = get_cwd("pwd");
			if (!directory) return (1);
			free(shell.dirs.cwd);
			shell.dirs.cwd = ft_strdup(directory);
		}

		if (print(STDOUT_FILENO, ft_strjoin(directory, "\n", J_FREE_VAL_1), P_FREE_RESET_PRINT)) {
			error_print("pwd: write error: %s", strerror(errno));
			return (1);
		}

		return (0);
	}

#pragma endregion
