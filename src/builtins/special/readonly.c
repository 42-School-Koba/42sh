#pragma region "Includes"
	
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_readonly_help(int format, int no_print) {
			char *name = "readonly";
			char *syntax = "readonly [-aAf] [name[=value] ...] or readonly -p";
			char *description = "Mark shell variables as unchangeable.";
			char *msg =
				"    Mark each NAME as read-only; the values of these NAMEs may not be\n"
				"    changed by subsequent assignment.  If VALUE is supplied, assign VALUE\n"
				"    before marking as read-only.\n\n"

				"    Options:\n"
				"      -a        refer to indexed array variables\n"
				"      -A        refer to associative array variables\n"
				"      -f        refer to shell functions\n"
				"      -n        refer to reference variables\n"
				"      -p        display a list of all readonly variables or functions,\n"
				"                depending on whether or not the -f option is given\n\n"

				"    Exit Status:\n"
				"      Returns success unless an invalid option is given or NAME is invalid.\n";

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
				"readonly 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Variable"

	// Como declare -r en el entorno global, con -a, -A y -n
	static int variable_readonly(t_parse_result *result, char *arg) {
		if (!arg) return (0);

		int set = VAR_READONLY;
		if (has_option(result, 'a', 0)) set |= VAR_ARRAY;
		if (has_option(result, 'A', 0)) set |= VAR_ASSOCIATIVE;
		if (has_option(result, 'n', 0)) set |= VAR_REFERENCE;
		return (declare_name(arg, set, 0, 0, "readonly"));
	}

#pragma endregion

#pragma region "Funcion"

	static int funcion_readonly(t_parse_result *result, char *arg) {
		if (!arg) return (0);

		(void) result;
		int ret = 0;

		return (ret);
	}

#pragma endregion

#pragma region "Readonly"

	int bt_readonly(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL,		NO_ARGUMENT, 0}
		};
		
		t_parse_result *result = parse_options(argc, argv, "aAfnp", NULL, long_opts, "readonly [-aAf] [name[=value] ...] or readonly -p", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);


		int ret = 0;

		if (find_long_option(result, "help"))		return (free_options(result), bt_readonly_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		if (!result->argc) {
			// if (has_option(result, 'f'))	function_print(shell.env, VAR_EXPORTED, SORT_NORMAL, 0);
			// else							variable_print(shell.env, VAR_READONLY, SORT_NORMAL, 0);
											variable_print(shell.env, VAR_READONLY, SORT_NORMAL, 0, 1);
			return (free_options(result), ret);
		}

		for (int i = 0; i < result->argc && !shell.discard; ++i) {
			if (has_option(result, 'f', 0))	ret = funcion_readonly(result, result->argv[i]);
			else							ret = variable_readonly(result, result->argv[i]);
		}

		return (free_options(result), ret);
	}

#pragma endregion
