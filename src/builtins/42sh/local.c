#pragma region "Includes"

	#include "internal/shell.h"
	#include "executor/function.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_local_help(int format, int no_print) {
			char *name = "local";
			char *syntax = " local [option] name[=value] ...";
			char *description = "Define local variables.";
			char *msg =
				"    Create a local variable called NAME, and give it VALUE.  OPTION can\n"
				"    be any option accepted by `declare'.\n\n"

				"    Local variables can only be used within a function; they are visible\n"
				"    only to the function where they are defined and its children.\n\n"

				"    Exit Status:\n"
				"      Returns success unless an invalid option is supplied, a variable\n"
				"      assignment error occurs, or the shell is not executing a function.\n";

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
				"local 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Add"

	// nombre[=valor] o nombre+=valor en el entorno de la función. Como bash: la variable nueva
	// hereda la exportación de la que tapa, sin valor queda declarada y vacía, y si ya es local
	// y no lleva valor no cambia. Una de solo lectura no se puede tapar
	static int add_local(const char *arg) {
		// local -: las opciones de set se restauran al volver
		if (!strcmp(arg, "-")) return (function_save_options());

		const char	*equal = strchr(arg, '=');
		size_t		len = (equal) ? (size_t)(equal - arg) : strlen(arg);
		int			append = (equal && len && arg[len - 1] == '+');
		char		*key = ft_strndup(arg, (append) ? len - 1 : len);

		if (!key) return (1);
		if (variable_validate(key)) {
			error_print("local: `%s': not a valid identifier", arg);
			free(key);
			return (1);
		}

		t_var *visible = variable_get(shell.env, key, 0);
		t_var *outer = variable_get(shell.env->parent, key, 0);
		int is_local = (visible && visible != outer);
		shell.error = 0;

		if (visible && (visible->flags & VAR_READONLY)) {
			error_print("local: %s: readonly variable", key);
			free(key);
			return (1);
		}
		if (is_local && !equal) {
			free(key);
			return (0);
		}

		int type = VAR_NONE;
		if (!is_local && outer && (outer->flags & VAR_EXPORTED)) type = VAR_EXPORTED;

		int ret = 0;
		if (variable_scalar_set(shell.env, key, (equal) ? equal + 1 : NULL, append, type, 1)) {
			if (shell.error == E_VAR_INVALID_TYPE)	error_print("local: %s: cannot assign to an array", key);
			else									error_print("local: %s: cannot assign", key);
			ret = 1;
		}
		free(key);
		return (ret);
	}

#pragma endregion

#pragma region "Local"

	int bt_local(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "", NULL, long_opts, "local [option] name[=value] ...", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_local_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		if (shell.env->sourced != SRC_FUNCTION) {
			error_print("local: can only be used in a function");
			return (free_options(result), 1);
		}

		// Sin nombres, las variables locales de la función
		if (!result->argc) {
			variable_print(shell.env, VAR_NONE, SORT_NORMAL, 1, 1);
			return (free_options(result), 0);
		}

		int ret = 0;
		for (int i = 0; i < result->argc; ++i)
			if (add_local(result->argv[i])) ret = 1;

		return (free_options(result), ret);
	}

#pragma endregion
