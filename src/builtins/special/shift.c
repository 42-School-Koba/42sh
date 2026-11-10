#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_shift_help(int format, int no_print) {
			char *name = "shift";
			char *syntax = "shift [n]";
			char *description = "Shift positional parameters.";
			char *msg =
				"    Rename the positional parameters $N+1,$N+2 ... to $1,$2 ...  If N is\n"
				"    not given, it is assumed to be 1.\n\n"

				"    Exit Status:\n"
				"      Returns success unless N is negative or greater than $#.\n";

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
				"shift 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Number"

	// Un entero con signo y blancos alrededor, sin desbordar un long
	static int shift_number(const char *text, long *number) {
		char *end = NULL;

		errno = 0;
		*number = strtol(text, &end, 10);
		if (end == text || errno == ERANGE) return (0);
		while (isspace((unsigned char)*end)) end++;
		return (*end == '\0');
	}

#pragma endregion

#pragma region "Shift"

	int bt_shift(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, NULL, NULL, long_opts, "shift [n]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_shift_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());


		// Como bash: primero el número, después el exceso de argumentos, que descarta el resto
		// de la orden. Un número negativo siempre es un error, y uno
		// mayor que $# solo se avisa con shift_verbose o en modo POSIX
		long count = 1;
		if (result->argc && !shift_number(result->argv[0], &count)) {
			error_print("shift: %s: numeric argument required", result->argv[0]);
			return (free_options(result), 1);
		}
		if (result->argc > 1) {
			error_print("shift: too many arguments");
			shell.discard = DISCARD_TOP;
			return (free_options(result), 1);
		}
		if (count < 0 || (count > shell.env->argc && (shell.options.shift_verbose || shell.options.posix))) {
			if (result->argc)	error_print("shift: %s: shift count out of range", result->argv[0]);
			else				error_print("shift: shift count out of range");
			return (free_options(result), 1);
		}
		if (count > shell.env->argc) return (free_options(result), 1);

		int ret = positional_params_shift(shell.env, (int)count);
		return (free_options(result), ret);
	}

#pragma endregion
