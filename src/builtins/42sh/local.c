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
			char *syntax = "local [option] name[=value] ...";
			char *description = "Define local variables.";
			char *msg =
				"\n"
				"Create a local variable called NAME, and give it VALUE.  OPTION can\n"
				"be any option accepted by `declare'.\n"
				"\n"
				"Local variables can only be used within a function; they are visible\n"
				"only to the function where they are defined and its children.\n"
				"\n"
				"Exit Status:\n"
				"Returns success unless an invalid option is supplied, a variable\n"
				"assignment error occurs, or the shell is not executing a function.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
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

#pragma region "Local"

	int bt_local(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "fFgIpaAcilnrtux", "aAcilnrtux", long_opts, "local [option] name[=value] ...", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_local_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		if (shell.env->sourced != SRC_FUNCTION) {
			error_print("local: can only be used in a function");
			return (free_options(result), 1);
		}

		// Las opciones son las de declare, como en bash. Sin nombres, las variables locales de la
		// función, y con -F, sin sus valores
		int functions = (has_option(result, 'f', 0) || has_option(result, 'F', 0));
		if (!result->argc && has_option(result, 'F', 0)) {
			variable_print(shell.env, VAR_NONE, SORT_NORMAL, 1, 2);
			return (free_options(result), builtin_write_check("local", 0));
		}
		if (!result->argc || (has_option(result, 'p', 0) && !functions)) {
			int ret = declare_print(result, "local", 1);
			return (free_options(result), ret);
		}
		// Con -f o -F, las funciones, como declare
		if (functions) {
			int ret = declare_functions(result, "local");
			return (free_options(result), builtin_write_check("local", ret));
		}

		// Las mismas reglas que declare dentro de una función; con -g, globales
		int ret = declare_names(result, "local", !has_option(result, 'g', 0));
		return (free_options(result), ret);
	}

#pragma endregion
