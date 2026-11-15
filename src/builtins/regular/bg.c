#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "executor/executor.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_bg_help(int format, int no_print) {
			char *name = "bg";
			char *syntax = "bg [job_spec ...]";
			char *description = "Move jobs to the background.";
			char *msg =
				"\n"
				"Place the jobs identified by each JOB_SPEC in the background, as if they\n"
				"had been started with `&'.  If JOB_SPEC is not present, the shell's notion\n"
				"of the current job is used.\n"
				"\n"
				"Exit Status:\n"
				"Returns success unless job control is not enabled or an error occurs.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"bg 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Bg"

	int bt_bg(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, NULL, NULL, long_opts, "bg [job_spec ...]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_bg_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		if (!job_control_active()) {
			error_print("bg: no job control");
			return (free_options(result), 1);
		}

		jobs_reap();
		int exit_code = 0;
		int count = result->argc;
		if (!count) count = 1;
		for (int i = 0; i < count; ++i) {
			const char	*spec = NULL;
			int			ambiguous = 0;
			if (result->argc) spec = result->argv[i];

			t_job *job = job_find(spec, "bg", &ambiguous);
			if (!job) {
				exit_code = job_spec_error("bg", spec, ambiguous);
				continue;
			}
			// Uno terminado que sigue en la tabla (en un script, hasta que lo lista jobs), como bash
			if (job_is_done(job)) {
				error_print("bg: job has terminated");
				exit_code = 1;
				continue;
			}
			// Como bash: uno que ya está en marcha solo avisa
			if (job_is_running(job)) {
				error_print("bg: job %d already in background", job->number);
				continue;
			}
			job_continue(job, 0);
		}

		return (free_options(result), exit_code);
	}

#pragma endregion
