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
				"\n"
				"Enables and disables builtin shell commands.  Disabling allows you to\n"
				"execute a disk command which has the same name as a shell builtin\n"
				"without using a full pathname.\n"
				"\n"
				"Options:\n"
				"  -a\tprint a list of builtins showing whether or not each is enabled\n"
				"  -n\tdisable each NAME or display a list of disabled builtins\n"
				"  -p\tprint the list of builtins in a reusable format\n"
				"  -s\tprint only the names of Posix `special' builtins\n"
				"\n"
				"Without options, each NAME is enabled.\n"
				"\n"
				"To use the `test' found in $PATH instead of the shell builtin\n"
				"version, type `enable -n test'.\n"
				"\n"
				"Exit Status:\n"
				"Returns success unless NAME is not a shell builtin or an error occurs.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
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

		// Como bash: sin nombres o con -p, la lista; -a todos, -n los deshabilitados y si no los
		// habilitados, y -s solo los especiales
		if (!result->argc || has_option(result, 'p', 0)) {
			int all = has_option(result, 'a', 0);
			int disabled = has_option(result, 'n', 0);
			builtin_print(all || !disabled, all || disabled, has_option(result, 's', 0));
			return (free_options(result), builtin_write_check("enable", 0));
		}

		// En modo restringido se pueden deshabilitar, pero no habilitar, como en bash
		if (shell.restricted && !has_option(result, 'n', 0)) {
			error_print("enable: restricted");
			return (free_options(result), 1);
		}

		int		ret = 0;
		char	*invalues = NULL;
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

		if (invalues) print(STDERR_FILENO, invalues, P_FREE_RESET_PRINT);

		return (free_options(result), builtin_write_check("enable", ret));
	}

#pragma endregion
