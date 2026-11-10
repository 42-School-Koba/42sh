// extern char **environ;
// total space used to store the environment and the arguments to the process is limited to {ARG_MAX} bytes.

#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "executor/executor.h"

	#include <errno.h>
	#include <signal.h>
	#include <stdio.h>
	#include <string.h>

	#include <signal.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_kill_help(int format, int no_print) {
			char *name = "kill";
			char *syntax = "kill [-s sigspec | -n signum | -sigspec] pid | jobspec ... or kill -l [sigspec]";
			char *description = "Send a signal to a job.";
			char *msg =
				"    Send the processes identified by PID or JOB_SPEC the signal named by\n"
				"    SIG_SPEC or SIGNUM.  If neither SIG_SPEC nor SIGNUM is present, then\n"
				"    SIGTERM is assumed.\n\n"

				"    Options:\n"
				"      -s sig    SIG is a signal name\n"
				"      -n sig    SIG is a signal number\n"
				"      -l        list the signal names; if arguments follow `-l' they are\n"
				"                assumed to be signal numbers for which names should be listed\n"
				"      -L        synonym for -l\n\n"

				"    Kill is a shell builtin for two reasons: it allows job IDs to be used\n"
				"    instead of process IDs, and allows processes to be killed if the limit\n"
				"    on processes that you can create is reached.\n\n"

				"    Exit Status:\n"
				"      Returns success unless an invalid option is given or an error occurs.\n";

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
				"kill 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Display Signal"

	// kill -l: la lista de bash. Con argumentos, el nombre sin SIG de un número (también de un
	// 128+n, el código de un proceso que ha matado una señal) o el número de un nombre
	static int display_signal(t_parse_result *result) {
		if (!result->argc) {
			signal_list(STDOUT_FILENO);
			return (0);
		}

		int exit_code = 0;
		for (int i = 0; i < result->argc; ++i) {
			const char *arg = result->argv[i];

			if (ft_isdigit_s(arg)) {
				long number = atol(arg);
				if (number > 128) number -= 128;
				const char *name = NULL;
				if (number > 0 && number < NSIG && strlen(arg) < 6) name = signal_to_str((int)number);
				if (!name) {
					error_print("kill: %s: invalid signal specification", arg);
					exit_code = 1;
					continue;
				}
				if (!strncmp(name, "SIG", 3)) name += 3;
				dprintf(STDOUT_FILENO, "%s\n", name);
				continue;
			}

			int sig = str_to_signal(arg);
			if (sig <= 0 || sig >= NSIG) {
				error_print("kill: %s: invalid signal specification", arg);
				exit_code = 1;
				continue;
			}
			dprintf(STDOUT_FILENO, "%d\n", sig);
		}
		return (exit_code);
	}

#pragma endregion

#pragma region "Get Signal"

	static int get_signal(t_parse_result *result) {
		int		sig_num = 15;
		char	*failed_signal = NULL;

		for (t_opt_value *curr = result->options; curr; curr = curr->next) {
			if (curr->opt == 's' || curr->opt == 'n') {
				sig_num = 0;
				if (curr->value[0] != '-' && ft_isdigit_s(curr->value))	sig_num = atoi(curr->value);
				else													sig_num = str_to_signal(curr->value);

				if (sig_num < 0 || sig_num > 64) failed_signal = curr->value;
			}
		}

		if (!result->options && !result->double_dash && result->argc && result->argv[0][0] == '-') {
			char *new_str = &result->argv[0][1];
			if (new_str[0] != '-' && ft_isdigit_s(new_str))	sig_num = atoi(new_str);
			else											sig_num = str_to_signal(new_str);

			if (sig_num < 0 || sig_num > 64) failed_signal = new_str;
			else {
				free(result->argv[0]);
				memmove(result->argv, result->argv + 1, result->argc * sizeof(char *));
				result->argc--;
			}
		}

		if (sig_num < 0 || sig_num > 64) {
			print(STDERR_FILENO, ft_strjoin(error_prefix(), ": kill: ",                            J_FREE_NONE), P_FREE_RESET);
			print(STDERR_FILENO, ft_strjoin(failed_signal, ": invalid signal specification\n", J_FREE_NONE), P_FREE_PRINT);

			return (-1);
		}

		return (sig_num);
	}

#pragma endregion

#pragma region "Send Signal"

	#pragma region "Job"

		// %trabajo: a todo el trabajo. Uno detenido recibe también SIGCONT con SIGTERM y SIGHUP,
		// para que pueda morir, como bash
		static int signal_job(const char *spec, int sig) {
			int		ambiguous = 0;
			t_job	*job = job_find(spec, "kill", &ambiguous);

			if (!job) return (job_spec_error("kill", spec, ambiguous));

			job_kill(job, sig);
			if (job_is_stopped(job) && (sig == SIGTERM || sig == SIGHUP)) job_kill(job, SIGCONT);
			return (0);
		}

	#pragma endregion

	#pragma region "Pid"

		// Un PID, o un grupo con un número negativo
		static int signal_pid(const char *arg, int sig) {
			const char	*digits = arg;
			if (*digits == '-') digits++;

			if (!*digits || !ft_isdigit_s(digits) || strlen(digits) > 10) {
				error_print("kill: %s: arguments must be process or job IDs", arg);
				return (1);
			}

			long pid = atol(arg);
			if (kill((pid_t)pid, sig)) {
				error_print("kill: (%ld) - %s", pid, strerror(errno));
				return (1);
			}
			return (0);
		}

	#pragma endregion

	static int send_signal(t_parse_result *result, int sig_num) {
		if (sig_num < 0 || sig_num >= NSIG) return (1);

		if (!result->argc) {
			print(STDERR_FILENO, "kill: usage: kill [-s sigspec | -n signum | -sigspec] pid | jobspec ... or kill -l [sigspec]\n", P_RESET_PRINT);
			return (2);
		}

		// Como bash, kill acaba bien si al menos una señal ha llegado
		jobs_reap();
		int sent = 0;
		for (int i = 0; i < result->argc; ++i) {
			const char *arg = result->argv[i];
			if (*arg == '%')	sent += !signal_job(arg, sig_num);
			else				sent += !signal_pid(arg, sig_num);
		}
		return (!sent);
	}

#pragma endregion

#pragma region "Kill"

	int bt_kill(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "Lls:n:", NULL, long_opts, "kill [-s sigspec | -n signum | -sigspec] pid | jobspec ... or kill -l [sigspec]", IGNORE_STRING);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_kill_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());


		int ret = 0;

		if (has_option(result, 'L', 0) || has_option(result, 'l', 0)) {
			ret = display_signal(result);
			return (free_options(result), ret);
		}

		int sig_num = get_signal(result);
		if (sig_num < 0) return (free_options(result), 1);
		ret = send_signal(result, sig_num);

		return (free_options(result), ret);
	}

#pragma endregion
