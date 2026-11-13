#pragma region "Includes"
	
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "executor/function.h"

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

	// El tipo de readonly -a o -A con valor: con los dos gana -a, salvo con una lista (...), que
	// bash declara antes de expandirla con -A
	int attribute_type(t_parse_result *result, const char *arg) {
		int array = has_option(result, 'a', 0);
		int associative = has_option(result, 'A', 0);
		const char *value = strchr(arg, '=');

		if (associative && (!array || (value && value[1] == '('))) return (VAR_ASSOCIATIVE);
		if (array) return (VAR_ARRAY);
		return (0);
	}

	// El filtro del listado de readonly -p y export -p: con -a solo los indexados, con -A
	// solo los asociativos
	int attribute_filter(t_parse_result *result, int attribute) {
		if (has_option(result, 'a', 0)) return (attribute | VAR_ARRAY);
		if (has_option(result, 'A', 0)) return (attribute | VAR_ASSOCIATIVE);
		return (attribute);
	}

	// Como declare -r en el entorno global. -n es deshacer, y readonly no se deshace: con -n
	// solo se asigna
	static int variable_readonly(t_parse_result *result, char *arg) {
		if (!arg) return (0);

		int undo = has_option(result, 'n', 0);
		return (declare_attribute(arg, (undo) ? 0 : VAR_READONLY, undo, attribute_type(result, arg), "readonly"));
	}

#pragma endregion

#pragma region "Funcion"

	static int function_readonly(const char *name) {
		t_function *function = function_find(name);
		if (!function) {
			error_print("readonly: %s: not a function", name);
			return (1);
		}

		function->readonly = 1;
		return (0);
	}

	// readonly -f sin nombres: las funciones de solo lectura, como declare -fr
	static void functions_readonly_print(void) {
		int count = 0;
		t_function **functions = functions_sorted(&count);

		for (int i = 0; i < count; ++i)
			if (functions[i]->readonly) function_print(functions[i], 1);
		free(functions);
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
			if (has_option(result, 'f', 0))	functions_readonly_print();
			else							variable_print(shell.env, attribute_filter(result, VAR_READONLY), SORT_NORMAL, 0, 1);
			return (free_options(result), builtin_write_check("readonly", ret));
		}

		for (int i = 0; i < result->argc && !shell.discard; ++i) {
			int failed = 0;
			if (has_option(result, 'f', 0))	failed = function_readonly(result->argv[i]);
			else							failed = variable_readonly(result, result->argv[i]);
			if (failed) ret = 1;
		}

		return (free_options(result), ret);
	}

#pragma endregion
