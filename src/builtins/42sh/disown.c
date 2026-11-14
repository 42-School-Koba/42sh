#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "executor/executor.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_disown_help(int format, int no_print) {
			char *name = "disown";
			char *syntax = "disown [-h] [-ar] [jobspec ... | pid ...]";
			char *description = "Remove jobs from current shell.";
			char *msg =
				"    Removes each JOBSPEC argument from the table of active jobs.  Without\n"
				"    any JOBSPECs, the shell uses its notion of the current job.\n\n"

				"    Options:\n"
				"      -a        remove all jobs if JOBSPEC is not supplied\n"
				"      -h        mark each JOBSPEC so that SIGHUP is not sent to the job if the\n"
				"                shell receives a SIGHUP\n"
				"      -r        remove only running jobs\n\n"

				"    Exit Status:\n"
				"      Returns success unless an invalid option or JOBSPEC is given.\n";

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
				"disown 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Disown"

	#pragma region "Apply"

		// -h deja el trabajo en la tabla sin que reciba SIGHUP al salir; si no, se olvida
		static void disown_job(t_job *job, int keep) {
			if (keep)	job->no_hangup = 1;
			else		job_delete(job);
		}

		// Un PID o una referencia a un trabajo
		static t_job *find_target(const char *target, int *ambiguous) {
			*ambiguous = 0;
			if (target[0] != '%' && ft_isdigit_s(target)) return (job_of_pid((pid_t)atol(target)));
			return (job_find(target, "disown", ambiguous));
		}

	#pragma endregion

	int bt_disown(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "har", NULL, long_opts, "disown [-h] [-ar] [jobspec ... | pid ...]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_disown_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		int keep = has_option(result, 'h', 0);
		int all = has_option(result, 'a', 0);
		int running = has_option(result, 'r', 0);
		int exit_code = 0;

		jobs_reap();
		if (!result->argc && (all || running)) {
			t_job *job = jobs_list();
			while (job) {
				t_job *next = job->next;
				if (!job->foreground && !job->internal && !job->launching && (!running || job_is_running(job))) disown_job(job, keep);
				job = next;
			}
			return (free_options(result), 0);
		}

		if (!result->argc) {
			t_job *job = job_current();
			if (!job) exit_code = job_spec_error("disown", NULL, 0);
			else disown_job(job, keep);
			return (free_options(result), exit_code);
		}

		for (int i = 0; i < result->argc; ++i) {
			int		ambiguous = 0;
			t_job	*job = find_target(result->argv[i], &ambiguous);
			if (!job) {
				exit_code = job_spec_error("disown", result->argv[i], ambiguous);
				continue;
			}
			disown_job(job, keep);
		}

		return (free_options(result), exit_code);
	}

#pragma endregion
