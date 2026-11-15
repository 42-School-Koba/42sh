#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_unalias_help(int format, int no_print) {
			char *name = "unalias";
			char *syntax = "unalias [-a] name [name ...]";
			char *description = "Remove each NAME from the list of defined aliases.";
			char *msg =
				"\n"
				"Options:\n"
				"  -a\tremove all alias definitions\n"
				"\n"
				"Return success unless a NAME is not an existing alias.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"unalias 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Unalias"

	int bt_unalias(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "a", NULL, long_opts, "unalias [-a] name [name ...]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_unalias_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());


		int ret = 0;

		if (!has_option(result, 'a', 0) && !result->argc) {
			print(STDERR_FILENO, "unalias: usage: unalias [-a] name [name ...]\n", P_RESET_PRINT);
			return (free_options(result), 2);
		}
		if (has_option(result, 'a', 0)) {
			alias_clear();
			return (free_options(result), 0);
		}

		for (int i = 0; i < result->argc; ++i) {
			if (alias_delete(result->argv[i])) {
				exit_error(E_ALIAS_NOT_FOUND, 1, "unalias: ", result->argv[i], EE_FREE_NONE, EE_RETURN);
				ret = 1;
			}
		}

		return (free_options(result), ret);
	}

#pragma endregion
