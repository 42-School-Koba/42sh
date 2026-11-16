#pragma region "Includes"
	
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "executor/function.h"
	#include "executor/executor.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_hash_help(int format, int no_print) {
			char *name = "hash";
			char *syntax = "hash [-lr] [-p pathname] [-dt] [name ...]";
			char *description = "Remember or display program locations.";
			char *msg =
				"\n"
				"Determine and remember the full pathname of each command NAME.  If\n"
				"no arguments are given, information about remembered commands is displayed.\n"
				"\n"
				"Options:\n"
				"  -d\tforget the remembered location of each NAME\n"
				"  -l\tdisplay in a format that may be reused as input\n"
				"  -p pathname\tuse PATHNAME as the full pathname of NAME\n"
				"  -r\tforget all remembered locations\n"
				"  -t\tprint the remembered location of each NAME, preceding\n"
				"\t\teach location with the corresponding NAME if multiple\n"
				"\t\tNAMEs are given\n"
				"Arguments:\n"
				"  NAME\tEach NAME is searched for in $PATH and added to the list\n"
				"\t\tof remembered commands.\n"
				"\n"
				"Exit Status:\n"
				"Returns success unless NAME is not found or an invalid option is given.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"hash 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Hash"

	int bt_hash(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "lrp:dt", NULL, long_opts, "hash [-lr] [-p pathname] [-dt] [name ...]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_hash_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());


		int clear		= has_option(result, 'r', 0);
		int targets		= has_option(result, 't', 0);
		int delete		= has_option(result, 'd', 0);
		int reusable	= has_option(result, 'l', 0);
		const char *pathname = get_option_value(result, 'p', 0);

		// En modo restringido, -p con una barra no vale, y sin ella tiene que estar en el PATH,
		// como en bash
		if (shell.restricted && pathname && strchr(pathname, '/')) {
			error_print("hash: %s: restricted", pathname);
			return (free_options(result), 1);
		}
		if (shell.restricted && pathname) {
			char *found = command_path(pathname, variable_scalar_get(shell.env, "PATH"));
			shell.error = 0;
			int executable = (found && *found && !access(found, X_OK));
			free(found);
			if (!executable) {
				error_print("hash: %s: not found", pathname);
				return (free_options(result), 1);
			}
		}

		// Como hash_builtin de bash: -t y -d necesitan nombres
		if (!result->argc && (delete || targets)) {
			error_print("hash: %s: option requires an argument", (delete) ? "-d" : "-t");
			return (free_options(result), 1);
		}

		// Sin nombres se lista la tabla, salvo con -r, que solo la vacía
		if (!result->argc && !clear) {
			int printed = hash_print(NULL, reusable, 0);
			int failed = (printed == -1);
			if (printed == 1 && !reusable) failed = print(STDOUT_FILENO, "hash: hash table empty\n", P_RESET_PRINT);
			free_options(result);
			if (failed == 1) return (error_print("hash: write error: %s", strerror(errno)), 1);
			return (0);
		}

		if (clear) hash_clear();

		int ret = 0;

		if (targets) {
			for (int i = 0; i < result->argc; ++i) {
				if (hash_print(result->argv[i], reusable, result->argc > 1) == 1) {
					error_print("hash: %s: not found", result->argv[i]);
					ret = 1;
				}
			}
			return (free_options(result), ret);
		}

		for (int i = 0; i < result->argc; ++i) {
			const char *name = result->argv[i];

			// Un nombre con barra no se busca ni se guarda
			if (strchr(name, '/')) continue;

			if (pathname) {
				if (is_directory((char *)pathname)) {
					error_print("hash: %s: %s", pathname, strerror(EISDIR));
					ret = 1;
				} else if (hash_add_path(name, pathname) && shell.error == E_NO_MEMORY) {
					ret = exit_error(E_NO_MEMORY, 1, "hash", NULL, EE_FREE_NONE, EE_RETURN);
					break;
				}
			} else if (delete) {
				if (hash_delete(name) && hash_exists()) {
					error_print("hash: %s: not found", name);
					ret = 1;
				}
			} else {
				// Las funciones y los builtins no se guardan, y no es un error
				t_builtin *builtin = builtin_find(name);
				if (function_find(name) || (builtin && !builtin->disabled)) continue;

				hash_delete(name);
				if (hash_add((char *)name)) {
					if (shell.error == E_NO_MEMORY) {
						ret = exit_error(E_NO_MEMORY, 1, "hash", NULL, EE_FREE_NONE, EE_RETURN);
						break;
					}
					error_print("hash: %s: not found", name);
					ret = 1;
				}
			}
		}

		return (free_options(result), ret);
	}

#pragma endregion
