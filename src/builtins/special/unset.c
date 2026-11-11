#pragma region "Includes"

	#include "internal/shell.h"
	#include "expansion/expansion.h"
	#include "executor/function.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_unset_help(int format, int no_print) {
			char *name = "unset";
			char *syntax = "unset [-f] [-v] [-n] [name ...]";
			char *description = "Unset values and attributes of shell variables.";
			char *msg =
			"    For each NAME, remove the corresponding variable.\n\n"

			"    Options:\n"
			"      -f        treat each NAME as a shell function\n"
			"      -v        treat each NAME as a shell variable\n"

			"    Without options, unset first tries to unset a variable.\n\n"

			"    Some variables cannot be unset; also see `readonly'.\n\n"

			"    Exit Status:\n"
			"      Returns success unless an invalid option is given or a NAME is read-only.\n";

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
				"unset 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Delete"

	// Sin -v ni -f, si no hay ninguna variable con ese nombre se borra la función, como en bash
	// unset a[i] y unset 'h[clave]': solo el elemento. a[@] y a[*] borran el array entero
	static int delete_element(char *arg) {
		char *bracket = strchr(arg, '[');
		size_t len = strlen(arg);
		if (!bracket || arg[len - 1] != ']') return (-1);

		char *name = ft_strndup(arg, bracket - arg);
		char *subscript = ft_strndup(bracket + 1, len - (bracket - arg) - 2);
		t_var *var = (name && subscript) ? variable_get(shell.env, name, 1) : NULL;
		shell.error = 0;

		int ret = 0;
		if (var && (var->flags & VAR_READONLY)) {
			error_print("unset: %s: cannot unset: readonly variable", name);
			ret = 1;
		}
		else if (var && (!strcmp(subscript, "@") || !strcmp(subscript, "*")))	variable_unset(shell.env, name, 1);
		else if (var && (var->flags & VAR_ASSOCIATIVE))							variable_assoc_remove(shell.env, name, subscript);
		else if (var && (var->flags & VAR_ARRAY)) {
			long	index = 0;
			int		failed = arith_subscript(subscript, &index);
			if (!failed && index < 0) {
				t_var	**elements = NULL;
				int		count = variable_elements(var, &elements);
				if (count > 0) index += atol(elements[count - 1]->key) + 1;
				free(elements);
			}
			if (failed) ret = 1;
			else if (index < 0) {
				error_print("unset: %s: bad array subscript", arg);
				ret = 1;
			}
			else variable_array_remove(shell.env, name, index);
		}
		else if (var && !strcmp(subscript, "0")) variable_unset(shell.env, name, 1);

		shell.error = 0;
		free(name);
		free(subscript);
		return (ret);
	}

	static int delete_variable(char *arg, int only_variable) {
		if (!arg) return (0);

		int element = delete_element(arg);
		if (element >= 0) return (element);

		t_var *var = variable_get(shell.env, arg, 1);
		if (var && var->flags & VAR_READONLY) {
			error_print("unset: %s: cannot unset: readonly variable", arg);
			return (1);
		}
		// Una local de la propia función queda declarada y vacía, y sigue tapando a la de fuera
		if (var && shell.env->parent && var != variable_get(shell.env->parent, arg, 1) && !(var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE))) {
			free(var->data.scalar);
			var->data.scalar = NULL;
			return (0);
		}
		if (var)					variable_unset(shell.env, arg, 1);
		else if (!only_variable)	function_unset(arg);

		return (0);
	}

	static int delete_function(char *arg) {
		if (!arg) return (0);

		function_unset(arg);
		return (0);
	}

#pragma endregion

#pragma region "Unset"

	int bt_unset(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "fvn", NULL, long_opts, "unset [-f] [-v] [-n] [name ...]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_unset_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());


		int ret = 0;

		if (has_option(result, 'f', 0) && has_option(result, 'v', 0)) {
			error_print("unset: cannot simultaneously unset a function and a variable");
			return (free_options(result), 1);
		}

		print(STDERR_FILENO, NULL, P_RESET);

		for (int i = 0; i < result->argc; ++i) {
			if (has_option(result, 'f', 0)) {
				if (delete_function(result->argv[i])) ret = 1;
			} else if (delete_variable(result->argv[i], has_option(result, 'v', 0))) {
				ret = 1;
			}
		}

		print(STDERR_FILENO, NULL, P_PRINT);

		return (free_options(result), ret);
	}

#pragma endregion
