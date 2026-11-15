#pragma region "Includes"

	#include "internal/shell.h"
	#include "executor/executor.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_continue_help(int format, int no_print) {
			char *name = "continue";
			char *syntax = "continue [n]";
			char *description = "Resume for, while, or until loops.";
			char *msg =
				"\n"
				"Resumes the next iteration of the enclosing FOR, WHILE or UNTIL loop.\n"
				"If N is specified, resumes the Nth enclosing loop.\n"
				"\n"
				"Exit Status:\n"
				"The exit status is 0 unless N is not greater than or equal to 1.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"continue 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Continue"

	int bt_continue(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, NULL, NULL, long_opts, "continue [n]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_continue_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());


		int ret = executor_loop_control("continue", result->argc, result->argv, 1);
		return (free_options(result), ret);
	}

#pragma endregion
