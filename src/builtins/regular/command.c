#pragma region "Includes"

	#include "executor/executor.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

	#include <stdio.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_command_help(int format, int no_print) {
			char *name = "command";
			char *syntax = "command [-pVv] command [arg ...]";
			char *description = "Execute a simple command or display information about commands.";
			char *msg =
			"    Runs COMMAND with ARGS suppressing shell function lookup, or display\n"
			"    information about the specified COMMANDs.  Can be used to invoke commands\n"
			"    on disk when a function with the same name exists.\n\n"

			"    Options:\n"
			"      -p        use a default value for PATH that is guaranteed to find all of\n"
			"                the standard utilities\n"
			"      -v        print a description of COMMAND similar to the `type' builtin\n"
			"      -V        print a more verbose description of each COMMAND\n\n"

			"    Exit Status:\n"
			"      Returns exit status of COMMAND, or failure if COMMAND is not found.\n";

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
				"command 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Command"

	static void release_options(void *data) {
		free_options(data);
	}

	// command -v y -V describen los comandos como type. Sin ellas, ejecuta el comando sin
	// buscar funciones; -p usa el PATH estándar del sistema
	int bt_command(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "pVv", NULL, long_opts, "command [-pVv] command [arg ...]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_command_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());
		if (!result->argc) return (free_options(result), 0);

		int flags = 0;
		for (t_opt_value *option = result->options; option; option = option->next) {
			if (option->opt == 'V') flags = DESCRIBE_SHORT | DESCRIBE_ABSPATH;
			if (option->opt == 'v') flags = DESCRIBE_REUSABLE;
		}
		int standard_path = has_option(result, 'p', 0);

		if (flags) {
			int found_any = 0;
			if (standard_path) flags |= DESCRIBE_STDPATH;
			for (int i = 0; i < result->argc; ++i) {
				int found = describe_command(result->argv[i], flags);
				fflush(stdout);
				if (!found && flags != DESCRIBE_REUSABLE) error_print("command: %s: not found", result->argv[i]);
				if (found) found_any = 1;
			}
			return (free_options(result), !found_any);
		}

		// El comando puede no volver, como un exit o un hijo que falla: las opciones se apuntan
		t_cleanup cleanup;
		cleanup_push(&cleanup, release_options, result);
		int exit_code = execute_argv(result->argc, result->argv, (standard_path) ? SEARCH_DEFAULT_PATH : SEARCH_DEFAULT);
		cleanup_pop(&cleanup);

		return (free_options(result), exit_code);
	}

#pragma endregion
