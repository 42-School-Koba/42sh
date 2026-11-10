#pragma region "Includes"

	#include "internal/shell.h"
	#include "executor/jobs.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_exit_help(int format, int no_print) {
			char *name = "exit";
			char *syntax = "exit [n]";
			char *description = "Exit the shell.";
			char *msg =
				"    Exits the shell with a status of N.\n"
				"    If N is omitted, the exit status is that of the last command executed.\n";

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
				"exit 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Request"

	#pragma region "Number"

		// Como bash: blancos alrededor, signo opcional y dígitos, sin desbordar un long
		static int exit_number(const char *text, long *number) {
			char *end = NULL;

			errno = 0;
			*number = strtol(text, &end, 10);
			if (end == text || errno == ERANGE) return (0);
			while (isspace((unsigned char)*end)) end++;

			return (*end == '\0');
		}

	#pragma endregion

	#pragma region "Request"

		// Lo comparten exit y logout. No se sale desde aquí: se marca la salida y cada marco de
		// encima, como un eval o un ., libera lo suyo al volver. main termina el shell con este
		// código, que va de 0 a 255
		int exit_request(int argc, char **argv) {
			long number = shell.exit_code;

			if (argc && !exit_number(argv[0], &number)) {
				number = exit_error(E_EXIT_NUMERIC, 2, "exit", argv[0], EE_FREE_NONE, EE_RETURN);
			} else if (argc > 1) {
				// Como en bash, no sale: descarta el resto de la orden
				exit_error(E_EXIT_ARGS, 1, "exit", NULL, EE_FREE_NONE, EE_RETURN);
				shell.discard = DISCARD_TOP;
				return (1);
			}

			shell.exit_code = (int)(((number % 256) + 256) % 256);
			shell.exit = 1;
			return (shell.exit_code);
		}

	#pragma endregion

#pragma endregion

#pragma region "Exit"

	int bt_exit(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, NULL, NULL, long_opts, "exit [n]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_exit_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());


		if (shell.login_shell  && shell.mode == MD_INTERACTIVE && !shell.is_child)	print(STDERR_FILENO, "logout\n", P_RESET_PRINT);
		if (!shell.login_shell && shell.mode == MD_INTERACTIVE && !shell.is_child)	print(STDERR_FILENO, "exit\n", P_RESET_PRINT);

		// Con trabajos detenidos, el primer exit solo avisa, como bash
		if (jobs_block_exit()) return (free_options(result), 1);

		int exit_code = exit_request(result->argc, result->argv);
		free_options(result);
		return (exit_code);
	}

#pragma endregion
