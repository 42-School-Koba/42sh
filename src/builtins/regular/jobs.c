#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "executor/executor.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_jobs_help(int format, int no_print) {
			char *name = "jobs";
			char *syntax = "jobs [-lnprs] [jobspec ...] or jobs -x command [args]";
			char *description = "Display status of jobs.";
			char *msg =
				"\n"
				"Lists the active jobs.  JOBSPEC restricts output to that job.\n"
				"Without options, the status of all active jobs is displayed.\n"
				"\n"
				"Options:\n"
				"  -l\tlists process IDs in addition to the normal information\n"
				"  -n\tlists only processes that have changed status since the last\n"
				"\t\tnotification\n"
				"  -p\tlists process IDs only\n"
				"  -r\trestrict output to running jobs\n"
				"  -s\trestrict output to stopped jobs\n"
				"\n"
				"If -x is supplied, COMMAND is run after all job specifications that\n"
				"appear in ARGS have been replaced with the process ID of that job's\n"
				"process group leader.\n"
				"\n"
				"Exit Status:\n"
				"Returns success unless an invalid option is given or an error occurs.\n"
				"If -x is used, returns the exit status of COMMAND.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"jobs 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Jobs"

	#pragma region "Execute"

		// jobs -x orden args: cada referencia a un trabajo se cambia por el PID de su líder y se
		// ejecuta la orden
		static int jobs_execute(int argc, char **argv) {
			char **args = calloc(argc + 1, sizeof(char *));
			if (!args) return (1);

			int exit_code = 0;
			for (int i = 0; i < argc && !exit_code; ++i) {
				if (argv[i][0] != '%') {
					args[i] = ft_strdup(argv[i]);
					continue;
				}
				int		ambiguous = 0;
				t_job	*job = job_find(argv[i], "jobs", &ambiguous);
				if (!job || !job->processes) {
					exit_code = job_spec_error("jobs", argv[i], ambiguous);
					continue;
				}
				pid_t pid = job->pgid;
				if (!pid) pid = job->processes->pid;
				args[i] = ft_itoa(pid);
			}

			if (!exit_code) exit_code = execute_argv(argc, args, 0);
			array_free(args);
			return (exit_code);
		}

	#pragma endregion

	#pragma region "List"

		// Lo que ya se ha listado queda avisado, y lo que había terminado se olvida en el punto
		// siguiente, como bash
		static void list_job(t_job *job, t_job_format format, int running, int stopped, int changed) {
			if (running && !job_is_running(job)) return;
			if (stopped && !job_is_stopped(job)) return;
			if (changed && job->notified) return;

			job_print(job, format, STDOUT_FILENO);
			job->notified = 1;
		}

	#pragma endregion

	int bt_jobs(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "lnprsx", NULL, long_opts, "jobs [-lnprs] [jobspec ...] or jobs -x command [args]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_jobs_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		// Como bash, jobs entre dos exit no cuenta: el segundo sale aunque haya trabajos detenidos
		if (shell.exit_warned && shell.exit_warned == shell.command_count - 1) shell.exit_warned = shell.command_count;

		jobs_reap();
		if (has_option(result, 'x', 0)) {
			int exit_code = 0;
			if (result->argc) exit_code = jobs_execute(result->argc, result->argv);
			return (free_options(result), exit_code);
		}

		t_job_format format = JOB_FORMAT_STANDARD;
		if (has_option(result, 'l', 0)) format = JOB_FORMAT_LONG;
		if (has_option(result, 'p', 0)) format = JOB_FORMAT_PID;
		int running = has_option(result, 'r', 0);
		int stopped = has_option(result, 's', 0);
		int changed = has_option(result, 'n', 0);

		// Como list_all_jobs de bash: antes de listar se olvidan los ya avisados, y lo listado se
		// olvida en el punto siguiente (jobs; wait %1 lo encuentra). Con trabajos, detrás de cada uno
		int exit_code = 0;
		if (!result->argc) {
			jobs_cleanup();
			for (t_job *job = jobs_list(); job; job = job->next) {
				if (!job->foreground && !job->internal && !job->launching) list_job(job, format, running, stopped, changed);
			}
		}
		for (int i = 0; i < result->argc; ++i) {
			int		ambiguous = 0;
			t_job	*job = job_find(result->argv[i], "jobs", &ambiguous);
			if (!job) {
				// Como bash, una referencia ambigua avisa de las dos cosas
				if (ambiguous) job_spec_error("jobs", result->argv[i], 1);
				exit_code = job_spec_error("jobs", result->argv[i], 0);
				continue;
			}
			list_job(job, format, running, stopped, changed);
			jobs_cleanup();
		}

		return (free_options(result), exit_code);
	}

#pragma endregion
