#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "executor/executor.h"
	#include "internal/sandbox.h"

	#include <errno.h>
	#include <signal.h>
	#include <string.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_suspend_help(int format, int no_print) {
			char *name = "suspend";
			char *syntax = "suspend [-f]";
			char *description = "Suspend shell execution.";
			char *msg =
				"\n"
				"Suspend the execution of this shell until it receives a SIGCONT signal.\n"
				"Unless forced, login shells and shells without job control cannot be\n"
				"suspended.\n"
				"\n"
				"Options:\n"
				"  -f\tforce the suspend, even if the shell is a login shell or job\n"
				"\t\tcontrol is not enabled.\n"
				"\n"
				"Exit Status:\n"
				"Returns success unless job control is not enabled or an error occurs.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"suspend 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Suspend"

	int bt_suspend(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "f", NULL, long_opts, "suspend [-f]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_suspend_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		int force = has_option(result, 'f', 0);
		free_options(result);

		// Como bash: sin control de trabajos no hay quien lo despierte, y un shell de login
		// solo con -f
		if (!job_control_active()) {
			error_print("suspend: cannot suspend: no job control");
			return (1);
		}
		if (shell.login_shell && !force) {
			error_print("suspend: cannot suspend a login shell");
			return (1);
		}

		// En el fuzzing, el grupo del shell es también el del forkserver de AFL: detenerlo
		// dejaría al fuzzer esperando para siempre
		if (!sandbox_kill_allowed(0, SIGSTOP)) {
			error_print("suspend: %s", strerror(errno));
			return (1);
		}

		// SIGTSTP está ignorada: SIGSTOP al grupo del shell. Al seguir, recupera el terminal
		kill(0, SIGSTOP);
		job_control_take_terminal(0);
		return (0);
	}

#pragma endregion
