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
			char *description = "Unset values and attributes of shell variables and functions.";
			char *msg =
				"\n"
				"For each NAME, remove the corresponding variable or function.\n"
				"\n"
				"Options:\n"
				"  -f\ttreat each NAME as a shell function\n"
				"  -v\ttreat each NAME as a shell variable\n"
				"  -n\ttreat each NAME as a name reference and unset the variable itself\n"
				"\t\trather than the variable it references\n"
				"\n"
				"Without options, unset first tries to unset a variable, and if that fails,\n"
				"tries to unset a function.\n"
				"\n"
				"Some variables cannot be unset; also see `readonly'.\n"
				"\n"
				"Exit Status:\n"
				"Returns success unless an invalid option is given or a NAME is read-only.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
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

	// Como unbind_array_element: en un array, @ y * lo vacían sin borrar la variable y un índice
	// negativo cuenta desde el final; en un asociativo son claves como las demás; en un escalar,
	// solo el índice 0 lo borra
	static int delete_element(t_var *var, const char *subscript) {
		const char *name = var->key;

		// La clave se vuelve a expandir, como en bash, salvo con assoc_expand_once
		if (var->flags & VAR_ASSOCIATIVE) {
			if (shell.options.assoc_expand_once) {
				variable_assoc_remove(shell.env, name, subscript);
				return (0);
			}
			char *key = expand_text(subscript, strlen(subscript), SEGMENT_WORD, 1);
			if (!key) return (1);
			variable_assoc_remove(shell.env, name, key);
			free(key);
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

		if (all) {
			t_var	**elements = NULL;
			int		count = variable_elements(var, &elements);
			for (int i = 0; i < count; ++i) variable_array_remove(shell.env, name, atol(elements[i]->key));
			free(elements);
			return (0);
		}

		if (arith_subscript(subscript, &index)) return (1);
		if (index < 0) {
			long max = variable_array_max_index(var);
			if (max >= 0) index = index_add(index, index_add(max, 1));
		}
		if (index < 0) {
			error_print("unset: [%s]: bad array subscript", subscript);
			return (1);
		}

		variable_array_remove(shell.env, name, index);
		return (0);
	}

	// Una variable normal. Una local de la propia función, también un array, queda declarada, sin
	// valor ni atributos, y sigue tapando a la de fuera, como en bash. Con localvar_unset, también
	// una local de una función de más arriba; sin ella, esa se borra y se ve la de fuera
	static void delete_variable(t_var *var) {
		int local_here = (shell.env->parent && var != variable_get(shell.env->parent, var->key, 1));
		shell.error = 0;
		int local_above = (shell.options.localvar_unset && var != variable_get(variable_global_env(shell.env), var->key, 1));
		shell.error = 0;
		if (local_here || local_above) {
			variable_make_unset(var);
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

		if (!only_function && !nameref && variable_array_reference(arg, &name, &subscript)) arg = name;

		// Una referencia a un elemento (declare -n r='a[1]') borra el elemento, como en bash
		if (!only_function && !nameref && !name && variable_reference_element(shell.env, arg, &name, &subscript)) arg = name;

		// Solo -v exige un nombre válido: sin opciones, puede ser una función con cualquier nombre
		if (only_variable && variable_validate(arg)) {
			error_print("unset: `%s': not a valid identifier", arg);
			free(name);
			free(subscript);
			return (1);
		}

		// Las de la pila no se pueden borrar, salvo FUNCNAME, como en bash. Un elemento de
		// FUNCNAME no se borra (los calcula la pila), como una asignación
		if (!only_function && function_stack_variable(arg)) {
			if (function_stack_flags(arg) & VAR_READONLY) {
				error_print("unset: %s: cannot unset%s", arg, (!strcmp(arg, "FUNCNAME")) ? ": readonly variable" : "");
				ret = 1;
			} else if (subscript && !strcmp(arg, "FUNCNAME")) ret = 0;
			else if (subscript || function_stack_unset(arg)) {
				error_print("unset: %s: cannot unset", arg);
				ret = 1;
			}
			free(name);
			free(subscript);
			return (ret);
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
			// La clave puede volver a expandirse, con un $(...) que crea un hijo: el nombre y el
			// índice tienen que poder liberarse si ese hijo sale
			t_cleanup name_cleanup, subscript_cleanup;
			expansion_hold(&name_cleanup, release_string, &name);
			expansion_hold(&subscript_cleanup, release_string, &subscript);
			ret = delete_element(var, subscript);
			cleanup_pop(&subscript_cleanup);
			cleanup_pop(&name_cleanup);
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

	static void release_options(void *data) {
		free_options(data);
	}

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

		// La clave de un elemento puede expandirse con un $(...), que crea un hijo
		t_cleanup cleanup;
		cleanup_push(&cleanup, release_options, result);
		for (int i = 0; i < result->argc; ++i)
			if (unset_name(result->argv[i], only_function, only_variable, nameref)) ret = 1;
		cleanup_pop(&cleanup);

		return (free_options(result), ret);
	}

#pragma endregion
