#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "executor/executor.h"
	#include "terminal/terminal.h"
	#include "internal/trap.h"

	#include <errno.h>
	#include <signal.h>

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

	#pragma region "Interrupted"

		// Una señal ha cortado la espera. Si está atrapada, wait vuelve en el acto con 128+n y
		// la trampa se ejecuta, como en bash. Un SIGINT sin trampa también corta la espera: el
		// punto seguro de después decide si se corta la línea o se termina. Devuelve 0 si hay
		// que seguir esperando
		static int interrupted(void) {
			if (traps_pending()) {
				int sig = traps_run_pending();
				if (sig) return (128 + sig);
			}
			if (terminal.pending_interrupt)	return (128 + SIGINT);
			if (terminal.pending_hangup)	return (128 + SIGHUP);
			return (0);
		}

		// Espera al siguiente cambio de un hijo. Devuelve 0, 128+n si una señal la corta o -1
		// si no quedan hijos
		static int wait_change(void) {
			while (jobs_wait_change()) {
				if (errno != EINTR) return (-1);
				int code = interrupted();
				if (code) return (code);
			}
			return (0);
		}

	#pragma endregion

	#pragma region "Id"

		// Un PID escrito en decimal o una referencia a un trabajo. Devuelve el trabajo, o NULL;
		// con un PID que no es de ningún trabajo, deja el PID en pid
		static t_job *parse_id(const char *id, pid_t *pid, int *exit_code) {
			*pid = 0;
			if (*id == '%') {
				int		ambiguous = 0;
				t_job	*job = job_find(id, "wait", &ambiguous);
				if (job && job->inherited) job = NULL;
				if (!job) {
					job_spec_error("wait", id, ambiguous);
					*exit_code = 127;
				}
				return (job);
			}

			long number = 0;
			for (const char *c = id; *c; ++c) {
				if (!isdigit((unsigned char)*c) || number > INT_MAX / 10) number = -1;
				if (number < 0) break;
				number = number * 10 + (*c - '0');
			}
			if (!*id || number < 0) {
				error_print("wait: `%s': not a pid or valid job spec", id);
				*exit_code = 1;
				return (NULL);
			}
			*pid = (pid_t)number;
			return (job_of_pid(*pid));
		}

	#pragma endregion

	#pragma region "Wait Pid"

		static t_process *find_process(t_job *job, pid_t pid) {
			for (t_process *process = job->processes; process; process = process->next) {
				if (process->pid == pid) return (process);
			}
			return (NULL);
		}

		// Un proceso de un trabajo, hasta que termine o se detenga. Uno ya olvidado da el estado
		// guardado; si no es un hijo de este shell, 127
		static int wait_pid(pid_t pid, int *found) {
			t_job	*job = job_of_pid(pid);
			int		status = 0;

			*found = 1;
			if (!job) {
				if (saved_status_find(pid, &status)) return (status_code(status));
				*found = 0;
				return (127);
			}

			t_process *process = find_process(job, pid);
			while (process->state == PROCESS_RUNNING) {
				int code = wait_change();
				if (code > 0) return (code);
				if (code < 0) break;
			}
			return (status_code(process->status));
		}

		// Un trabajo entero: su código es el del pipeline
		static int wait_job(t_job *job) {
			while (job_is_running(job)) {
				int code = wait_change();
				if (code > 0) return (code);
				if (code < 0) break;
			}
			return (job_exit_code(job));
		}

	#pragma endregion

	#pragma region "Wait Ids"

		// wait id...: espera a cada uno y devuelve el código del último. Lo recogido se avisa
		// después, en el punto seguro, como bash
		static int wait_ids(int argc, char **argv, const char *variable, int *waited) {
			int exit_code = 0;

			for (int i = 0; i < argc; ++i) {
				pid_t	pid = 0;
				t_job	*job = parse_id(argv[i], &pid, &exit_code);

				if (job && !pid) {
					exit_code = wait_job(job);
					set_pid_variable(variable, job_last_pid(job));
					job_collected(job);
					*waited = 1;
					continue;
				}
				if (!pid) continue;

				int found = 0;
				exit_code = wait_pid(pid, &found);
				if (!found) {
					error_print("wait: pid %ld is not a child of this shell", (long)pid);
					continue;
				}
				set_pid_variable(variable, pid);
				t_job *owner = job_of_pid(pid);
				if (!owner) continue;
				job_collected(owner);
				*waited = 1;
				// En modo POSIX se olvida ya, también su estado, como bash: un segundo wait PID da
				// error
				if (shell.options.posix) {
					jobs_notify_point();
					jobs_collected_apply(1);
					saved_status_delete(pid);
				}
			}

			return (exit_code);
		}

		// Como el final de wait_for_any_job de bash: avisa de lo que haya, sin olvidar nada más,
		// y olvida el que devuelve, guardando su estado para un wait PID
		static int next_found(t_job *job, const char *variable) {
			int code = job_exit_code(job);

			set_pid_variable(variable, job_last_pid(job));
			jobs_notify_status();
			for (t_process *process = job->processes; process; process = process->next)
				saved_status_add(process->pid, process->status);
			job_delete(job);
			return (code);
		}

		// wait -n [id...]: el primero que termine de los trabajos que seguían en marcha. Los ya
		// recogidos no cuentan, como en bash. 127 si no hay ninguno
		static int wait_next(int argc, char **argv, const char *variable) {
			int exit_code = 0;
			int pending = 0;

			for (t_job *job = jobs_list(); job; job = job->next) job->pending = 0;
			for (int i = 0; i < argc; ++i) {
				pid_t	pid = 0;
				t_job	*job = parse_id(argv[i], &pid, &exit_code);
				if (job) job->pending = 1;
				// Un PID que ya no es un trabajo (terminado y avisado), como en bash
				else if (pid) error_print("wait: %ld: no such job", (long)pid);
			}
			// Como wait_for_any_job de bash: antes de esperar, uno que ya ha terminado y del que no
			// se ha avisado (en un script, los que se quedan en la tabla hasta jobs)
			for (t_job *job = jobs_list(); job; job = job->next) {
				if (job->foreground || job->inherited || job->internal || job->launching || job->notified) continue;
				if ((argc && !job->pending) || !job_is_done(job)) continue;
				return (next_found(job, variable));
			}
			for (t_job *job = jobs_list(); job; job = job->next) {
				if (!argc && !job->foreground && !job->inherited && !job->launching) job->pending = 1;
				if (!job_is_running(job)) job->pending = 0;
				pending += job->pending;
			}
			if (!pending) return (127);

			while (1) {
				for (t_job *job = jobs_list(); job; job = job->next) {
					if (!job->pending || job_is_running(job)) continue;
					job->pending = 0;
					return (next_found(job, variable));
				}
				int code = wait_change();
				if (code > 0) return (code);
				if (code < 0) return (127);
			}
		}

		// wait sin argumentos: todos los que estén en marcha, y después se olvidan sus estados
		static int wait_all(int *waited) {
			for (t_job *job = jobs_list(); job; job = job->next) {
				if (job->foreground || job->inherited || job->launching) continue;
				// Uno detenido no terminaría nunca: se avisa y no se espera, como bash
				if (job_is_stopped(job) && job->processes)
					error_print("wait: warning: job %d[%ld] stopped", job->number, (long)job->processes->pid);
				int running = job_is_running(job);
				if (running) *waited = 1;
				while (job_is_running(job)) {
					int code = wait_change();
					if (code > 0) return (code);
					if (code < 0) break;
				}
				// Fuera del modo interactivo, el del último & que ya había terminado se guarda, como
				// mark_dead_jobs_as_notified de bash: true & sleep 1; wait; wait $! aún lo encuentra
				if (!running && shell.mode != MD_INTERACTIVE && job_last_pid(job) == shell.last_background) continue;
				job->waited = 1;
				job_collected(job);
			}
			saved_status_clear();
			return (0);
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

		// -f: sin estados intermedios que esperar, es lo mismo
		jobs_reap();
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
		int waited = 0;
		int all = (!has_option(result, 'n', 0) && !result->argc);
		if (has_option(result, 'n', 0))	exit_code = wait_next(result->argc, result->argv, variable);
		else if (result->argc)			exit_code = wait_ids(result->argc, result->argv, variable, &waited);
		else							exit_code = wait_all(&waited);
		// Lo recogido se avisa aquí, con las redirecciones de wait, como bash: wait $! 2>/dev/null
		// no escribe nada. Como wait_for, solo si se ha esperado a un trabajo: wait %9 sin ese
		// trabajo no olvida nada. wait -n ya lo ha hecho sin olvidar nada más
		if (waited) jobs_notify_point();
		jobs_collected_apply(all);

		return (free_options(result), exit_code);
	}

#pragma endregion
