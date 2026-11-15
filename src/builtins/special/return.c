#pragma region "Includes"

	#include "internal/shell.h"
	#include "internal/trap.h"
	#include "executor/executor.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_return_help(int format, int no_print) {
			char *name = "return";
			char *syntax = "return [n]";
			char *description = "Return from a shell function.";
			char *msg =
				"\n"
				"Causes a function or sourced script to exit with the return value\n"
				"specified by N.  If N is omitted, the return status is that of the\n"
				"last command executed within the function or script.\n"
				"\n"
				"Exit Status:\n"
				"Returns N, or failure if the shell is not executing a function or script.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"return 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Return"

	int bt_return(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, NULL, NULL, long_opts, "return [n]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_return_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());


		// Como bash: primero el número (que da 2 si no lo es) y después el exceso de argumentos,
		// que descarta el resto de la orden. Sin número, el código de la última orden o, dentro
		// de una trampa, el de antes de la trampa
		int ret = shell.exit_code;
		if (trap_running()) ret = trap_status();
		long number = 0;
		if (result->argc && !executor_number(result->argv[0], &number)) {
			error_print("return: %s: numeric argument required", result->argv[0]);
			ret = 2;
		} else if (result->argc > 1) {
			error_print("return: too many arguments");
			shell.discard = DISCARD_TOP;
			return (free_options(result), 1);
		} else if (result->argc) {
			ret = (int)(number & 255);
		}

		if (!shell.call_depth && !shell.source_level) {
			error_print("return: can only `return' from a function or sourced script");
			return (free_options(result), 2);
		}

		shell.returning = 1;
		return (free_options(result), ret);
	}

#pragma endregion
