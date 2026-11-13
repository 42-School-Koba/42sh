// Aplicar redirecciones permanentes al proceso actual (sin crear un subshell).
// Reemplazar el proceso actual por otro comando (cuando se usa con un comando explícito).

#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "terminal/input.h"
	#include "parser/parser.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "executor/function.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_eval_help(int format, int no_print) {
			char *name = "eval";
			char *syntax = "eval [arg ...]";
			char *description = " Execute arguments as a shell command.";
			char *msg =
				"    Combine ARGs into a single string, use the result as input to the shell,\n"
				"    and execute the resulting commands.\n\n"

				"    Exit Status:\n"
				"      Returns exit status of command or success if command is null.\n";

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
				"eval 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Dirs"

	int bt_eval(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "", NULL, long_opts, "eval [arg ...]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_eval_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		char *command = NULL;
		for (int i = 0; i < result->argc; ++i) {
			if (!command)	command = ft_strdup(result->argv[i]);
			else			command = ft_strjoin_sep(command, " ", result->argv[i], J_FREE_VAL_1);
			if (!command) {
				exit_error(E_NO_MEMORY, 1, "eval", NULL, EE_FREE_NONE, EE_RETURN);
				return (free_options(result), 1);
			}
		}

		// Se lee como un script más: órdenes completas de una en una, con los errores con el
		// prefijo eval. Las órdenes pueden no volver, como un exit: el texto se apunta
		free_options(result);
		if (!command) return (0);

		// Sin pila para anidar más, descarta la orden, como el EVALNEST_MAX de bash
		if (executor_stack_exhausted()) {
			error_print("eval: maximum eval nesting level exceeded (%d)", shell.eval_depth);
			shell.discard = DISCARD_COMMAND;
			free(command);
			return (1);
		}

		t_cleanup cleanup;
		cleanup_push(&cleanup, free, command);
		struct s_call *outer_call = shell.eval_call;
		shell.eval_call = shell.call;
		shell.eval_depth++;
		int exit_code = run_string(command, SOURCE_EVAL);
		shell.eval_depth--;
		shell.eval_call = outer_call;
		cleanup_pop(&cleanup);
		free(command);

		return (exit_code);
	}

#pragma endregion
