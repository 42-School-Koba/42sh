#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "executor/executor.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_fg_help(int format, int no_print) {
			char *name = "fg";
			char *syntax = "fg [job_spec]";
			char *description = "Move job to the foreground.";
			char *msg =
				"\n"
				"Place the job identified by JOB_SPEC in the foreground, making it the\n"
				"current job.  If JOB_SPEC is not present, the shell's notion of the\n"
				"current job is used.\n"
				"\n"
				"Exit Status:\n"
				"Status of command placed in foreground, or failure if an error occurs.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"fg 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Fg"

	int bt_fg(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, NULL, NULL, long_opts, "fg [job_spec]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_fg_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		// Sin control de trabajos no hay nada que traer, como bash
		if (!job_control_active()) {
			error_print("fg: no job control");
			return (free_options(result), 1);
		}

		const char	*spec = NULL;
		int			ambiguous = 0;
		if (result->argc) spec = result->argv[0];
		jobs_reap();
		t_job *job = job_find(spec, "fg", &ambiguous);
		if (!job) {
			job_spec_error("fg", spec, ambiguous);
			return (free_options(result), 1);
		}

		// Uno terminado que sigue en la tabla (en un script, hasta que lo lista jobs), como bash
		if (job_is_done(job)) {
			error_print("fg: job has terminated");
			return (free_options(result), 1);
		}

		free_options(result);
		return (job_continue(job, 1));
	}

#pragma endregion
