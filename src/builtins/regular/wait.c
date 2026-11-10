#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "executor/executor.h"

	#include <ctype.h>
	#include <limits.h>
	#include <stdio.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_wait_help(int format, int no_print) {
			char *name = "wait";
			char *syntax = "wait [-fn] [-p var] [id ...]";
			char *description = "Wait for job completion and return exit status.";
			char *msg =
				"    Waits for each process identified by an ID, which may be a process ID or a\n"
				"    job specification, and reports its termination status.  If ID is not\n"
				"    given, waits for all currently active child processes, and the return\n"
				"    status is zero.  If ID is a job specification, waits for all processes\n"
				"    in that job's pipeline.\n\n"

				"    If the -n option is supplied, waits for a single job from the list of IDs,\n"
				"    or, if no IDs are supplied, for the next job to complete and returns its\n"
				"    exit status.\n\n"

				"    If the -p option is supplied, the process or job identifier of the job\n"
				"    for which the exit status is returned is assigned to the variable VAR\n"
				"    named by the option argument. The variable will be unset initially, before\n"
				"    any assignment. This is useful only when the -n option is supplied.\n\n"

				"    If the -f option is supplied, and job control is enabled, waits for the\n"
				"    specified ID to terminate, instead of waiting for it to change status.\n\n"

				"    Exit Status:\n"
				"    Returns the status of the last ID; fails if ID is invalid or an invalid\n"
				"    option is given, or if -n is supplied and the shell has no unwaited-for\n"
				"    children.\n";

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
				"wait 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Wait"

	#pragma region "Identifier"

		// Un nombre de variable válido para -p
		static int is_identifier(const char *name) {
			if (!name || (!isalpha((unsigned char)*name) && *name != '_')) return (0);
			for (const char *c = name + 1; *c; ++c) {
				if (!isalnum((unsigned char)*c) && *c != '_') return (0);
			}
			return (1);
		}

		// -p var: el PID del que se ha esperado
		static void set_pid_variable(const char *name, pid_t pid) {
			char number[32];

			if (!name || pid <= 0) return;
			snprintf(number, sizeof(number), "%d", pid);
			variable_scalar_set(shell.env, name, number, 0, VAR_NONE, 0);
		}

	#pragma endregion

	#pragma region "Id"

		// Un PID escrito en decimal. Hasta el control de trabajos (etapa 4) no hay %trabajo, y un
		// id que no es un número ni un trabajo es un error. Devuelve 0 si no es un PID válido
		static pid_t parse_id(const char *id, int *exit_code) {
			if (*id == '%') {
				error_print("wait: %s: no such job", id);
				*exit_code = 127;
				return (0);
			}

			long pid = 0;
			for (const char *c = id; *c; ++c) {
				if (!isdigit((unsigned char)*c) || pid > INT_MAX / 10) pid = -1;
				if (pid < 0) break;
				pid = pid * 10 + (*c - '0');
			}
			if (!*id || pid < 0) {
				error_print("wait: `%s': not a pid or valid job spec", id);
				*exit_code = 1;
				return (0);
			}
			return ((pid_t)pid);
		}

	#pragma endregion

	#pragma region "Wait Ids"

		// wait id...: espera a cada uno y devuelve el código del último
		static int wait_ids(int argc, char **argv, const char *variable) {
			int exit_code = 0;

			for (int i = 0; i < argc; ++i) {
				pid_t pid = parse_id(argv[i], &exit_code);
				if (!pid && exit_code) continue;

				int found = 0;
				exit_code = background_wait(pid, &found);
				if (!found) {
					error_print("wait: pid %ld is not a child of this shell", (long)pid);
					continue;
				}
				set_pid_variable(variable, pid);
			}

			return (exit_code);
		}

		// wait -n [id...]: el primero que termine
		static int wait_next(int argc, char **argv, const char *variable) {
			pid_t	*pids = NULL;
			int		count = 0;
			int		exit_code = 0;

			if (argc) {
				pids = calloc(argc, sizeof(pid_t));
				if (!pids) return (1);
			}
			for (int i = 0; i < argc; ++i) {
				pid_t pid = parse_id(argv[i], &exit_code);
				if (pid) pids[count++] = pid;
			}

			pid_t finished = 0;
			if (!argc || count) exit_code = background_wait_any(pids, count, &finished);
			set_pid_variable(variable, finished);
			free(pids);
			return (exit_code);
		}

	#pragma endregion

	int bt_wait(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "fnp:", NULL, long_opts, "wait [-fn] [-p var] [id ...]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_wait_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		// -f solo cambia algo con control de trabajos
		const char *variable = NULL;
		if (has_option(result, 'p', 0)) {
			variable = get_option_value(result, 'p', 0);
			if (!is_identifier(variable)) {
				error_print("wait: `%s': not a valid identifier", variable);
				return (free_options(result), 1);
			}
			variable_unset(shell.env, variable, 0);
		}

		int exit_code = 0;
		if (has_option(result, 'n', 0))	exit_code = wait_next(result->argc, result->argv, variable);
		else if (result->argc)			exit_code = wait_ids(result->argc, result->argv, variable);
		else							background_wait_all();

		return (free_options(result), exit_code);
	}

#pragma endregion
