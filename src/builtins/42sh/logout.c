#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_logout_help(int format, int no_print) {
			char *name = "logout";
			char *syntax = "logout [n]";
			char *description = "Exit a login shell.";
			char *msg =
				"\n"
				"Exits a login shell with exit status N.  Returns an error if not executed\n"
				"in a login shell.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"logout 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Logout"

	int bt_logout(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, NULL, NULL, long_opts, "logout [n]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_logout_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());


		if (!shell.login_shell) {
			exit_error(E_EXIT_NO_LOGIN, 1, "logout", NULL, EE_FREE_NONE, EE_RETURN);
			return (free_options(result), 1);
		}

		if (shell.interactive && !shell.is_child)	print(STDERR_FILENO, "logout\n", P_RESET_PRINT);

		int previous = shell.exit_code;
		int exit_code = exit_request(result->argc, result->argv);
		if (shell.exit) startup_logout(previous);
		exit_code = shell.exit_code;
		free_options(result);
		return (exit_code);
	}

#pragma endregion
