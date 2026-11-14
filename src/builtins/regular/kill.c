// extern char **environ;
// total space used to store the environment and the arguments to the process is limited to {ARG_MAX} bytes.

#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "executor/executor.h"
	#include "internal/sandbox.h"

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
	// 128+n, el código de un proceso que ha matado una señal; 0 es EXIT) o el número de un nombre
	static int display_signal(int argc, char **argv) {
		if (!argc) {
			signal_list(STDOUT_FILENO);
			return (0);
		}

		int exit_code = 0;
		for (int i = 0; i < argc; ++i) {
			const char *arg = argv[i];

			if (ft_isdigit_s(arg)) {
				long number = (strlen(arg) < 12) ? atol(arg) : -1;
				if (number > 128) number -= 128;
				const char *name = NULL;
				if (!number) name = "EXIT";
				else if (number > 0 && number < NSIG) name = signal_to_str((int)number);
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
			if (sig < 0 || sig >= NSIG) {
				error_print("kill: %s: invalid signal specification", arg);
				exit_code = 1;
				continue;
			}
			dprintf(STDOUT_FILENO, "%d\n", sig);
		}
		return (exit_code);
	}

#pragma endregion

#pragma region "Decode Signal"

	// Como decode_signal de bash: un número de 0 a NSIG o un nombre, con SIG o sin él y sin
	// distinguir mayúsculas. -1 si no es una señal
	static int decode_signal(const char *spec) {
		if (ft_isdigit_s(spec)) {
			long number = (strlen(spec) < 12) ? atol(spec) : -1;
			return ((number >= 0 && number < NSIG) ? (int)number : -1);
		}

		int sig = str_to_signal(spec);
		return ((sig >= 0 && sig < NSIG) ? sig : -1);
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
			if (!sandbox_kill_allowed(job_last_pid(job), sig)) {
				error_print("kill: %s: %s", spec, strerror(errno));
				return (1);
			}

			// Uno terminado que sigue en la tabla (en un script, hasta que lo lista jobs) ya no
			// tiene grupo: ESRCH, como bash
			if (job_kill(job, sig)) {
				error_print("kill: (%ld) - %s", (long)job->pgid, strerror(errno));
				return (1);
			}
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
			if (!sandbox_kill_allowed((pid_t)pid, sig) || kill((pid_t)pid, sig)) {
				error_print("kill: (%ld) - %s", pid, strerror(errno));
				return (1);
			}
			return (0);
		}

	#pragma endregion

	static int send_signal(int argc, char **argv, int sig_num) {
		// Como bash, kill acaba bien si al menos una señal ha llegado
		jobs_reap();
		int sent = 0;
		for (int i = 0; i < argc; ++i) {
			const char *arg = argv[i];
			if (*arg == '%')	sent += !signal_job(arg, sig_num);
			else				sent += !signal_pid(arg, sig_num);
		}
		return (!sent);
	}

#pragma endregion

#pragma region "Kill"

	static int usage(void) {
		dprintf(STDERR_FILENO, "kill: usage: kill [-s sigspec | -n signum | -sigspec] pid | jobspec ... or kill -l [sigspec]\n");
		return (2);
	}

	// Como kill_builtin de bash, que no usa getopt: -l y -L listan; -s y -n llevan la señal en
	// la palabra siguiente, o pegada (-sTERM, -n9); -- termina las opciones, y la primera -algo
	// es la señal. Por eso -sigterm es -s igterm, como en bash
	int bt_kill(int argc, char **argv) {
		if (argc > 1 && !strcmp(argv[1], "--help"))		return (bt_kill_help(HELP_NORMAL, 0));
		if (argc > 1 && !strcmp(argv[1], "--version"))	return (version());
		if (argc < 2) return (usage());

		int			listing = 0, saw_signal = 0;
		int			sig = SIGTERM;
		const char	*sigspec = "TERM";
		int			i = 1;

		while (i < argc) {
			const char *word = argv[i];

			if (!strcmp(word, "-l") || !strcmp(word, "-L")) {
				listing = 1;
				i++;
			} else if (!strcmp(word, "-s") || !strcmp(word, "-n")) {
				if (i + 1 >= argc) {
					error_print("kill: %s: option requires an argument", word);
					return (1);
				}
				sigspec = argv[i + 1];
				sig = decode_signal(sigspec);
				saw_signal = 1;
				i += 2;
			} else if ((word[0] == '-' && word[1] == 's' && isalpha((unsigned char)word[2]))
					|| (word[0] == '-' && word[1] == 'n' && isdigit((unsigned char)word[2]))) {
				sigspec = word + 2;
				sig = decode_signal(sigspec);
				saw_signal = 1;
				i++;
			} else if (!strcmp(word, "--")) {
				i++;
				break;
			} else if (!strcmp(word, "-?")) {
				return (usage());
			} else if (word[0] == '-' && !saw_signal) {
				sigspec = word + 1;
				sig = decode_signal(sigspec);
				saw_signal = 1;
				i++;
			} else break;
		}

		if (listing) return (display_signal(argc - i, argv + i));
		if (sig < 0) {
			error_print("kill: %s: invalid signal specification", sigspec);
			return (1);
		}
		if (i >= argc) return (usage());

		return (send_signal(argc - i, argv + i, sig));
	}

#pragma endregion
