#pragma region "Includes"
	
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "executor/function.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_hash_help(int format, int no_print) {
			char *name = "hash";
			char *syntax = "hash [-lr] [-p pathname] [-dt] [name ...]";
			char *description = "Remember or display program locations.";
			char *msg =
				"    Determine and remember the full pathname of each command NAME.\n"
				"    If no arguments are given, information about remembered commands is displayed.\n\n"

				"    Options:\n"
				"      -d               forget the remembered location of each NAME\n"
				"      -l               display in a format that may be reused as input\n"
				"      -p pathname      use PATHNAME as the full pathname of NAME\n"
				"      -r               forget all remembered locations\n"
				"      -t               print the remembered location of each NAME, preceding\n"
				"                       each location with the corresponding NAME if multiple\n"
				"                       NAMEs are given\n"
				"    Arguments:\n"
				"      NAME             Each NAME is searched for in $PATH and added to the list\n"
				"                       of remembered commands.\n\n"

				"    Exit Status:\n"
				"      Returns success unless NAME is not found or an invalid option is given.\n";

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
