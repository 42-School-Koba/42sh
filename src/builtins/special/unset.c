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

	// Como valid_array_reference de bash: nombre[subíndice], con un nombre válido y un subíndice no vacío
	static int array_reference(const char *arg, char **name, char **subscript) {
		const char	*bracket = strchr(arg, '[');
		size_t		len = ft_strlen(arg);
		if (!bracket || bracket == arg || arg[len - 1] != ']' || (size_t)(bracket - arg) + 2 >= len) return (0);

		*name = ft_strndup(arg, bracket - arg);
		if (!*name || variable_validate(*name)) return (free(*name), *name = NULL, 0);

		*subscript = ft_strndup(bracket + 1, len - (bracket - arg) - 2);
		if (!*subscript) return (free(*name), *name = NULL, 0);

		return (1);
	}

	// Como unbind_array_element: en un array, @ y * lo vacían sin borrar la variable y un índice
	// negativo cuenta desde el final; en un asociativo son claves como las demás; en un escalar,
	// solo el índice 0 lo borra
	static int delete_element(t_var *var, const char *subscript) {
		const char *name = var->key;

		if (var->flags & VAR_ASSOCIATIVE) {
			variable_assoc_remove(shell.env, name, subscript);
			return (0);
		}

		int all = (!strcmp(subscript, "@") || !strcmp(subscript, "*"));
		long index = 0;

		if (!(var->flags & VAR_ARRAY)) {
			if (all || arith_subscript(subscript, &index)) {
				if (all) error_print("unset: %s: not an array variable", name);
				return (1);
			}
			if (index) {
				error_print("unset: %s: not an array variable", name);
				return (1);
			}
			variable_unset(shell.env, name, 1);
			return (0);
		}

		t_var	**elements = NULL;
		int		count = variable_elements(var, &elements);

		if (all) {
			for (int i = 0; i < count; ++i) variable_array_remove(shell.env, name, atol(elements[i]->key));
			free(elements);
			return (0);
		}

		if (arith_subscript(subscript, &index)) return (free(elements), 1);
		if (index < 0 && count > 0) index += atol(elements[count - 1]->key) + 1;
		free(elements);
		if (index < 0) {
			error_print("unset: [%s]: bad array subscript", subscript);
			return (1);
		}

		variable_array_remove(shell.env, name, index);
		return (0);
	}

	// Una variable normal. Una local de la propia función queda declarada y vacía, y sigue tapando a la de fuera
	static void delete_variable(t_var *var) {
		if (shell.env->parent && var != variable_get(shell.env->parent, var->key, 1) && !(var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE))) {
			free(var->data.scalar);
			var->data.scalar = NULL;
			return;
		}

		char *key = ft_strdup(var->key);
		if (key) variable_unset(shell.env, key, 1);
		free(key);
	}

	// Como el bucle de unset_builtin de bash. Sin -f ni -v, si no hay variable se borra la función
	static int unset_name(const char *arg, int only_function, int only_variable, int nameref) {
		char	*name = NULL;
		char	*subscript = NULL;
		int		ret = 0;

		if (!only_function && !nameref && array_reference(arg, &name, &subscript)) arg = name;

		// Solo -v exige un nombre válido: sin opciones, puede ser una función con cualquier nombre
		if (only_variable && variable_validate(arg)) {
			error_print("unset: `%s': not a valid identifier", arg);
			free(name);
			free(subscript);
			return (1);
		}

		t_function	*function = NULL;
		t_var		*var = NULL;

		if (only_function) function = function_find(arg);
		else var = variable_get(shell.env, arg, !nameref);
		shell.error = 0;

		if (!var && !nameref && !only_variable && !only_function) function = function_find(arg);

		if (var && (var->flags & VAR_READONLY)) {
			error_print("unset: %s: cannot unset: readonly variable", var->key);
			ret = 1;
		} else if (function && function->readonly) {
			error_print("unset: %s: cannot unset: readonly function", arg);
			ret = 1;
		} else if (var && subscript) {
			ret = delete_element(var, subscript);
		} else if (function) {
			function_unset(arg);
		} else if (var && nameref) {
			// unset -n solo borra la referencia, no lo que nombra; si no es una referencia, nada
			if (var->flags & VAR_REFERENCE) variable_unset(shell.env, arg, 0);
		} else if (var) {
			delete_variable(var);
		}

		free(name);
		free(subscript);
		return (ret);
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
		int only_function	= has_option(result, 'f', 0);
		int only_variable	= has_option(result, 'v', 0);
		int nameref			= has_option(result, 'n', 0) && !only_function;

		if (only_function && only_variable) {
			error_print("unset: cannot simultaneously unset a function and a variable");
			return (free_options(result), 1);
		}

		for (int i = 0; i < result->argc; ++i)
			if (unset_name(result->argv[i], only_function, only_variable, nameref)) ret = 1;

		return (free_options(result), ret);
	}

#pragma endregion
