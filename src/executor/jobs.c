#pragma region "Includes"

	#include "executor/executor.h"
	#include "executor/jobs.h"
	#include "terminal/readinput/termcaps.h"
	#include "terminal/terminal.h"
	#include "internal/shell.h"
	#include "internal/trap.h"
	#include "internal/sandbox.h"
	#include "utils/utils.h"

	#include <errno.h>
	#include <signal.h>
	#include <stdio.h>
	#include <string.h>
	#include <sys/wait.h>
	#include <unistd.h>

	// Ancho de la columna del estado en la lista de trabajos, como en bash
	#define LONGEST_SIGNAL_DESC		24

#pragma endregion

#pragma region "Variables"

	static t_job	*g_jobs;			// por número, de menor a mayor
	static t_job	*g_current;			// %+
	static t_job	*g_previous;		// %-

#pragma endregion

#pragma region "State"

	int job_is_running(const t_job *job) {
		for (const t_process *process = job->processes; process; process = process->next) {
			if (process->state == PROCESS_RUNNING) return (1);
		}
		return (0);
	}

	// Ninguno en marcha y alguno detenido
	int job_is_stopped(const t_job *job) {
		if (job_is_running(job)) return (0);
		for (const t_process *process = job->processes; process; process = process->next) {
			if (process->state == PROCESS_STOPPED) return (1);
		}
		return (0);
	}

	int job_is_done(const t_job *job) {
		for (const t_process *process = job->processes; process; process = process->next) {
			if (process->state != PROCESS_DONE) return (0);
		}
		return (1);
	}

	static const t_process *last_process(const t_job *job) {
		const t_process *process = job->processes;

		while (process && process->next) process = process->next;
		return (process);
	}

	pid_t job_last_pid(const t_job *job) {
		const t_process *process = last_process(job);

		if (!process) return (0);
		return (process->pid);
	}

	// El proceso que da el código del trabajo: el último, o con pipefail el último que falla
	static const t_process *deciding_process(const t_job *job) {
		const t_process *deciding = last_process(job);

		if (!shell.options.pipefail) return (deciding);
		for (const t_process *process = job->processes; process; process = process->next) {
			if (status_code(process->status)) deciding = process;
		}
		return (deciding);
	}

	int job_exit_code(const t_job *job) {
		const t_process *deciding = deciding_process(job);

		if (!deciding) return (0);
		return (status_code(deciding->status));
	}

	int jobs_have_stopped(void) {
		for (t_job *job = g_jobs; job; job = job->next) {
			if (job_is_stopped(job)) return (1);
		}
		return (0);
	}

	int jobs_have_running(void) {
		for (t_job *job = g_jobs; job; job = job->next) {
			if (!job->foreground && !job->internal && job_is_running(job)) return (1);
		}
		return (0);
	}

#pragma endregion

#pragma region "Current"

	t_job *job_current(void) {
		return (g_current);
	}

	t_job *job_previous(void) {
		return (g_previous);
	}

	char job_marker(const t_job *job) {
		if (job == g_current)	return ('+');
		if (job == g_previous)	return ('-');
		return (' ');
	}

	// El trabajo que se acaba de lanzar con &, mientras se elige el actual
	static const t_job *g_starting;

	// El más nuevo que cumple la condición, sin contar el que se está esperando en primer plano
	// ni los que ya han terminado, como job_last_running de bash. El que se acaba de lanzar cuenta
	// como en marcha aunque ya haya terminado: bash lo da por vivo, porque aún no lo ha recogido
	static t_job *newest(int stopped_only, const t_job *except) {
		t_job *found = NULL;

		for (t_job *job = g_jobs; job; job = job->next) {
			if (job == except || job->foreground || job->internal || job->launching) continue;
			if (job_is_done(job) && job != g_starting) continue;
			if (stopped_only && !job_is_stopped(job)) continue;
			found = job;
		}
		return (found);
	}

	// Como set_current_job de bash: el anterior es el antiguo actual si está detenido, si no el
	// detenido más nuevo, y si no el más nuevo
	void jobs_set_current(t_job *job) {
		if (job != g_current) {
			g_previous = g_current;
			g_current = job;
		}
		if (g_previous && g_previous != g_current && job_is_stopped(g_previous)) return;

		g_previous = newest(1, g_current);
		if (!g_previous) g_previous = newest(0, g_current);
	}

	// Como reset_current de bash: el actual es un trabajo detenido si lo hay, y si no el más nuevo
	static void reset_current(void) {
		t_job *candidate = NULL;

		if (g_current && !g_current->foreground && job_is_stopped(g_current))			candidate = g_current;
		else if (g_previous && !g_previous->foreground && job_is_stopped(g_previous))	candidate = g_previous;
		else candidate = newest(1, NULL);
		if (!candidate) candidate = newest(0, NULL);

		if (candidate) jobs_set_current(candidate);
		else g_current = g_previous = NULL;
	}

#pragma endregion

#pragma region "Table"

	#pragma region "Free"

		static void processes_free(t_process *process) {
			while (process) {
				t_process *next = process->next;
				free(process->text);
				free(process);
				process = next;
			}
		}

		static void job_free(t_job *job) {
			processes_free(job->processes);
			free(job->wd);
			free(job);
		}

		// Lo quita de la tabla sin tocar el actual y el anterior
		static void job_unlink(t_job *job) {
			for (t_job **link = &g_jobs; *link; link = &(*link)->next) {
				if (*link != job) continue;
				*link = job->next;
				break;
			}
			if (g_current == job)	g_current = NULL;
			if (g_previous == job)	g_previous = NULL;
		}

		// Como delete_job de bash: el actual solo se recalcula si era el actual o el anterior
		void job_delete(t_job *job) {
			int was_marked = (job == g_current || job == g_previous);

			job_unlink(job);
			job_free(job);
			if (was_marked) reset_current();
		}

		// En un hijo, los trabajos del padre se siguen viendo, como en bash: jobs | wc los cuenta.
		// Pero no son suyos: no se avisan, no se esperan y no se pueden traer
		void jobs_inherit(void) {
			for (t_job *job = g_jobs; job; job = job->next) {
				job->inherited = 1;
				job->notified = 1;
			}
		}

		// Al salir: se liberan todos
		void jobs_clear(void) {
			while (g_jobs) {
				t_job *next = g_jobs->next;
				job_free(g_jobs);
				g_jobs = next;
			}
			g_current = g_previous = NULL;
		}

	#pragma endregion

	#pragma region "Start"

		// Un trabajo nuevo, con el número siguiente al más alto, como bash
		// Antes se olvidan los terminados ya avisados, como stop_pipeline de bash: su número queda
		// libre para el nuevo
		t_job *job_start(int foreground) {
			jobs_cleanup();
			t_job *job = calloc(1, sizeof(t_job));
			if (!job) return (NULL);

			int number = 0;
			t_job **link = &g_jobs;
			while (*link) {
				if ((*link)->number > number) number = (*link)->number;
				link = &(*link)->next;
			}
			job->number = number + 1;
			job->foreground = foreground;
			job->notified = 1;
			// Hasta job_background, uno en segundo plano está a medio lanzar: como the_pipeline en
			// bash, no es un trabajo para jobs, wait, %n ni los avisos. Una trampa DEBUG entre sus
			// procesos podría si no olvidarlo con el primero ya terminado y dejarlo liberado
			job->launching = !foreground;
			if (shell.dirs.cwd) job->wd = ft_strdup(shell.dirs.cwd);
			*link = job;
			return (job);
		}

		// El de una sustitución de comandos o de procesos: como en bash, no gasta número, no
		// tiene grupo de procesos propio, no se lista ni se avisa, y si lo mata una señal no se
		// dice. Uno en segundo plano (<(...)) se olvida al terminar, guardando su estado para wait
		t_job *job_start_internal(int foreground) {
			t_job *job = calloc(1, sizeof(t_job));
			if (!job) return (NULL);

			job->foreground = foreground;
			job->notified = 1;
			job->internal = 1;
			t_job **link = &g_jobs;
			while (*link) link = &(*link)->next;
			*link = job;
			return (job);
		}

		// Si no se ha llegado a crear ningún proceso
		void job_abandon(t_job *job) {
			if (job) job_delete(job);
		}

		void job_add_process(t_job *job, pid_t pid, char *text) {
			t_process *process = calloc(1, sizeof(t_process));
			if (!process) {
				free(text);
				return;
			}

			process->pid = pid;
			process->state = PROCESS_RUNNING;
			process->text = text;

			t_process **link = &job->processes;
			while (*link) link = &(*link)->next;
			*link = process;
		}

	#pragma endregion

	#pragma region "Spawn"

		// Crea un proceso del trabajo. Con control de trabajos, el primero es el líder del grupo
		// y todos entran en él, desde el padre y desde el hijo por la carrera. En el hijo, la
		// tabla se vacía: job ya no existe allí
		pid_t job_spawn(t_job *job) {
			pid_t pid = spawn();
			if (pid < 0) return (pid);

			if (pid == 0) {
				if (job->internal)	shell.options.monitor = 0;
				else				job_control_child(job);
				jobs_inherit();
				saved_status_clear();
				traps_child_reset();
				signals_default(0);
				return (0);
			}

			if (job_control_active() && !job->internal) {
				if (!job->pgid) job->pgid = pid;
				setpgid(pid, job->pgid);
			}
			return (pid);
		}

	#pragma endregion

	t_job *jobs_list(void) {
		return (g_jobs);
	}

	t_job *job_by_number(int number) {
		for (t_job *job = g_jobs; job; job = job->next) {
			if (job->number == number) return (job);
		}
		return (NULL);
	}

	// El trabajo de un proceso hijo. Los heredados del padre no son hijos de este shell
	t_job *job_of_pid(pid_t pid) {
		for (t_job *job = g_jobs; job; job = job->next) {
			if (job->inherited) continue;
			for (t_process *process = job->processes; process; process = process->next) {
				if (process->pid == pid) return (job);
			}
		}
		return (NULL);
	}

#pragma endregion

#pragma region "Update"

	// Un cambio de estado que ha devuelto waitpid. Uno que no es de la tabla se ignora
	static void process_update(pid_t pid, int status) {
		sandbox_child_status(pid, status);
		for (t_job *job = g_jobs; job; job = job->next) {
			for (t_process *process = job->processes; process; process = process->next) {
				if (process->pid != pid) continue;

				if (WIFSTOPPED(status))			process->state = PROCESS_STOPPED;
				else if (WIFCONTINUED(status))	process->state = PROCESS_RUNNING;
				else							process->state = PROCESS_DONE;
				if (!WIFCONTINUED(status)) process->status = status;
				if (process->state == PROCESS_DONE) coproc_reaped(pid);
				job->notified = 0;
				job->kept = 0;
				// Uno que se detiene en segundo plano pasa a ser el actual, y el que lo era el anterior,
				// como en bash: con varios emacs & detenidos, el último es %+ y el penúltimo %-
				if (WIFSTOPPED(status) && !job->foreground && job_is_stopped(job)) jobs_set_current(job);
				return;
			}
		}
	}

	// Recoge sin esperar todos los cambios de estado pendientes
	void jobs_reap(void) {
		int		status = 0;
		pid_t	pid;

		while ((pid = waitpid(-1, &status, WNOHANG | WUNTRACED | WCONTINUED)) > 0)
			process_update(pid, status);
	}

	// Espera al siguiente cambio de estado de cualquier hijo. Devuelve -1 con errno si no hay
	// hijos (ECHILD) o si una señal corta la espera (EINTR)
	int jobs_wait_change(void) {
		int		status = 0;
		pid_t	pid = waitpid(-1, &status, WUNTRACED | WCONTINUED);

		if (pid < 0) return (-1);
		process_update(pid, status);
		return (0);
	}

	// Si un hijo ha desaparecido sin pasar por waitpid, como al heredar la tabla, se da por
	// terminado para no esperarlo nunca
	static void mark_lost(t_job *job) {
		for (t_process *process = job->processes; process; process = process->next) {
			if (process->state == PROCESS_DONE) continue;
			process->state = PROCESS_DONE;
			process->status = 0;
		}
	}

#pragma endregion

#pragma region "Print"

	#pragma region "Status"

		// Como printable_job_status de bash
		static void status_text(const t_job *job, const t_process *process, t_job_format format, char *out, size_t size) {
			if (format == JOB_FORMAT_STANDARD && job_is_stopped(job))	snprintf(out, size, "Stopped");
			else if (job_is_running(job))								snprintf(out, size, "Running");
			else if (WIFSTOPPED(process->status))						snprintf(out, size, "%s", signal_description(WSTOPSIG(process->status)));
			else if (WIFSIGNALED(process->status))						snprintf(out, size, "%s", signal_description(WTERMSIG(process->status)));
			else if (WEXITSTATUS(process->status))						snprintf(out, size, "Exit %d", WEXITSTATUS(process->status));
			else														snprintf(out, size, "Done");
		}

		// El directorio con ~ en lugar de HOME, como polite_directory_format
		static void append_directory(t_text *out, const char *directory) {
			const char	*home = variable_scalar_get(shell.env, "HOME");
			size_t		home_len = 0;

			if (home) home_len = strlen(home);
			if (home_len > 1 && !strncmp(directory, home, home_len) && (directory[home_len] == '/' || !directory[home_len])) {
				text_append_char(out, '~');
				directory += home_len;
			}
			text_append(out, directory, strlen(directory));
		}

	#pragma endregion

	#pragma region "Process"

		// Un proceso de la lista, como print_pipeline de bash. En formato normal el estado es el
		// del último y la tubería va en una línea; en largo, cada proceso con su PID y su estado,
		// que no se repite si es igual al del primero
		static void process_line(t_text *out, const t_job *job, const t_process *process, t_job_format format) {
			const t_process	*first = job->processes;
			const t_process	*last = last_process(job);
			const t_process	*shown = last;
			char			buffer[128];
			int				show_status = 1;

			if (format == JOB_FORMAT_LONG) shown = process;
			if (process != first && format == JOB_FORMAT_LONG)	text_append(out, "     ", 5);
			else if (process != first)							text_append(out, " |", 2);
			if (format == JOB_FORMAT_LONG) {
				snprintf(buffer, sizeof(buffer), "%5ld", (long)process->pid);
				text_append(out, buffer, strlen(buffer));
			}
			text_append_char(out, ' ');

			status_text(job, shown, format, buffer, sizeof(buffer));
			if (process != first) {
				if (format != JOB_FORMAT_LONG) show_status = 0;
				else if (shown->state == first->state && shown->status == first->status) buffer[0] = '\0';
			}
			if (show_status) {
				int width = (int)strlen(buffer);
				text_append(out, buffer, width);
				if (!width) width = 2;
				for (int i = width; i < LONGEST_SIGNAL_DESC; ++i) text_append_char(out, ' ');
				if (shown->state == PROCESS_DONE && WIFSIGNALED(shown->status) && WCOREDUMP(shown->status))
					text_append(out, "(core dumped) ", 14);
			}

			if (process != first && format == JOB_FORMAT_LONG) text_append(out, "| ", 2);
			if (process->text) text_append(out, process->text, strlen(process->text));

			if (process == last) {
				if (job_is_running(job) && !job->foreground) text_append(out, " &", 2);
				if (job->wd && shell.dirs.cwd && strcmp(job->wd, shell.dirs.cwd)) {
					text_append(out, "  (wd: ", 7);
					append_directory(out, job->wd);
					text_append_char(out, ')');
				}
			}
			if (format == JOB_FORMAT_LONG || process == last) text_append_char(out, '\n');
		}

	#pragma endregion

	// [1]+  Running                 sleep 9 &
	void job_print(t_job *job, t_job_format format, int fd) {
		char	buffer[64];
		t_text	out = {0};

		if (!job->processes) return;
		if (format == JOB_FORMAT_PID) {
			snprintf(buffer, sizeof(buffer), "%ld\n", (long)job->processes->pid);
			text_append(&out, buffer, strlen(buffer));
		} else {
			snprintf(buffer, sizeof(buffer), "[%d]%c ", job->number, job_marker(job));
			text_append(&out, buffer, strlen(buffer));
			for (const t_process *process = job->processes; process; process = process->next)
				process_line(&out, job, process, format);
		}

		size_t	len = out.len;
		char	*line = text_take(&out);
		if (line) write(fd, line, len);
		free(line);
	}

#pragma endregion

#pragma region "Notify"

	#pragma region "Signaled"

		// Un trabajo en segundo plano que ha matado una señal que no sea SIGINT, SIGPIPE ni
		// SIGTERM se avisa en el formato de los mensajes de error, con su PID, como bash. En
		// modo interactivo con control de trabajos va en la lista normal
		static int signaled_report(t_job *job) {
			const t_process	*deciding = deciding_process(job);

			if (!deciding || !WIFSIGNALED(deciding->status)) return (0);
			if (job_control_active() && shell.interactive) return (0);

			int sig = WTERMSIG(deciding->status);
			if (sig == SIGINT || sig == SIGPIPE || sig == SIGTERM) return (0);

			signal_report(job->processes, deciding, 1);
			return (1);
		}

	#pragma endregion

	#pragma region "Done"

		// Antes de olvidarlo se guardan sus códigos, para un wait posterior por PID
		// Uno que ha recogido un wait sin argumentos ya no se guarda: wait PID daría error, como bash
		static void job_forget(t_job *job) {
			for (t_process *process = job->processes; process && !job->waited; process = process->next)
				saved_status_add(process->pid, process->status);
			job_delete(job);
		}

	#pragma endregion

	// Hay algún trabajo en segundo plano terminado o detenido del que avisar
	int jobs_need_notify(void) {
		jobs_reap();
		for (t_job *job = g_jobs; job; job = job->next) {
			if (job->foreground || job->internal || job->launching || job->notified || job->inherited || job_is_running(job)) continue;
			if (job_control_active() || job_is_done(job)) return (1);
		}
		return (0);
	}

	// startup_state 0 de bash: un script o la entrada estándar, fuera de una sustitución. Con -c y
	// en los hijos de las sustituciones es 2
	static int reading_script(void) {
		if (shell.substitution) return (0);
		return (shell.mode == MD_FILE || shell.mode == MD_STDIN);
	}

	// En un script (reading_script), los que terminan sin señal y los detenidos no se avisan:
	// se quedan en la tabla sin avisar hasta que los muestra jobs o los recoge wait, y los
	// números siguen subiendo. POSIX pide guardar sus estados para un wait posterior
	static int kept_for_jobs(t_job *job) {
		if (!reading_script()) return (0);
		if (job_is_stopped(job)) return (1);

		const t_process *deciding = deciding_process(job);
		return (!deciding || !WIFSIGNALED(deciding->status));
	}

	// Como notify_of_job_status de bash, cuándo no se avisa de nada: en modo interactivo sin
	// control de trabajos (también en sus subshells y sustituciones), en un hijo de $(...) o de
	// <(...) y, en modo POSIX, con -c. Los terminados se olvidan; fuera del modo interactivo,
	// salvo el del último & ($!), que se guarda hasta que lo muestra jobs o lo recoge wait. Los
	// detenidos se quedan
	typedef enum e_silent {
		SILENT_NONE,
		SILENT_ALL,							// se olvidan todos los terminados
		SILENT_KEEP_LAST					// todos menos el de $!
	} t_silent;

	static t_silent silent_notify(void) {
		if (shell.interactive) {
			if (job_control_active()) return (SILENT_NONE);
			return (SILENT_ALL);
		}
		if (reading_script()) return (SILENT_NONE);
		if (shell.substitution || shell.options.posix) return (SILENT_KEEP_LAST);
		return (SILENT_NONE);
	}

	// Olvida los terminados de los que ya se ha avisado, como cleanup_dead_jobs de bash
	void jobs_cleanup(void) {
		t_job *job = g_jobs;

		while (job) {
			t_job *next = job->next;
			if (!job->foreground && !job->inherited && !job->launching && job->notified && job_is_done(job)) job_forget(job);
			job = next;
		}
	}

	// Los puntos en los que bash avisa: al acabar de esperar un trabajo en primer plano
	// (wait_for), en wait y detrás de la trampa DEBUG, y al leer una línea nueva (shell_getc),
	// que en modo interactivo es antes del prompt. No detrás de cada orden: kill -9 $!; wait $!
	// 2>/dev/null no avisa hasta wait, con su redirección
	void jobs_notify_point(void) {
		jobs_reap();
		jobs_notify();
	}

	// Lo que recoge wait queda avisado, como en wait_for_job de bash, pero después del punto de
	// aviso de wait (jobs_collected_apply): se olvida en el punto siguiente, así que dos wait %1
	// en la misma línea de un script dan los dos su código. Los que ha matado una señal se avisan
	// en ese punto, con las redirecciones de wait
	void job_collected(t_job *job) {
		job->collected = 1;
	}

	// Detrás del punto de aviso de wait. cleanup: se olvidan ya, como hace bash con wait sin
	// argumentos y, en modo POSIX, con wait PID
	void jobs_collected_apply(int cleanup) {
		for (t_job *job = g_jobs; job; job = job->next) {
			if (job->collected && job_is_done(job)) job->notified = 1;
			job->collected = 0;
		}
		if (cleanup) jobs_cleanup();
	}

	// Avisa de los trabajos en segundo plano que han cambiado y olvida los que han terminado.
	// Con control de trabajos, con la lista de bash; sin él, solo los que ha matado una señal.
	// En modo interactivo se llama antes de cada prompt, y si no, después de cada orden
	void jobs_notify(void) {
		jobs_notify_status();
		// Se olvidan después de avisar de todos, para que las marcas + y - no cambien a mitad
		jobs_cleanup();
	}

	// Lo de jobs_notify sin olvidar nada, como notify_of_job_status de bash
	void jobs_notify_status(void) {
		t_silent silent = silent_notify();

		for (t_job *job = g_jobs; job; job = job->next) {
			// Como bash, solo se avisa de los terminados y los detenidos
			if (job->internal) job->notified = 1;
			// Uno que ya se queda en la tabla no se vuelve a mirar hasta que cambie: un script con
			// miles de & no repasa todos los terminados detrás de cada orden
			if (job->kept || job->launching || job->foreground || job->notified || job->inherited || job_is_running(job)) continue;
			if (kept_for_jobs(job)) {
				job->kept = 1;
				continue;
			}
			if (silent != SILENT_NONE) {
				int last = (silent == SILENT_KEEP_LAST && job_last_pid(job) == shell.last_background);
				if (job_is_done(job) && !last) job->notified = 1;
				continue;
			}

			job->notified = 1;
			if (job_is_done(job)) {
				if (!signaled_report(job) && job_control_active()) job_print(job, JOB_FORMAT_STANDARD, STDERR_FILENO);
			} else if (job_is_stopped(job) && job_control_active()) {
				// Como bash, en un shell no interactivo con un salto de línea delante
				if (!shell.interactive) write(STDERR_FILENO, "\n", 1);
				job_print(job, JOB_FORMAT_STANDARD, STDERR_FILENO);
			}
		}
	}

#pragma endregion

#pragma region "Wait"

	#pragma region "Stopped"

		// Ctrl+Z: el trabajo pasa a segundo plano detenido y es el actual. El salto de línea va
		// detrás del ^Z que escribe el terminal
		static int job_stopped(t_job *job) {
			const t_process *stopped = job->processes;

			while (stopped && stopped->state != PROCESS_STOPPED) stopped = stopped->next;
			if (job_control_terminal() >= 0) {
				job->has_tmodes = !tcgetattr(job_control_terminal(), &job->tmodes);
				job_control_take_terminal(1);
			}

			job->foreground = 0;
			job->notified = 1;
			jobs_set_current(job);
			write(STDERR_FILENO, "\n", 1);
			job_print(job, JOB_FORMAT_STANDARD, STDERR_FILENO);

			if (!stopped) return (128 + SIGTSTP);
			return (128 + WSTOPSIG(stopped->status));
		}

	#pragma endregion

	#pragma region "Interrupted"

		// Como bash: si el trabajo en primer plano muere por SIGINT, el modo interactivo no
		// ejecuta el resto de la línea, y un shell no interactivo que también ha recibido el
		// SIGINT termina con él. Si el hijo lo ha atrapado y ha salido sin más, se sigue
		static void job_interrupted(const t_process *deciding) {
			int killed = (deciding && WIFSIGNALED(deciding->status) && WTERMSIG(deciding->status) == SIGINT);

			if (shell.interactive) {
				if (killed) shell.interrupted = 1;
				return;
			}
			if (!terminal.pending_interrupt) return;
			if (killed) {
				shell_die_by_signal(SIGINT);
				return;
			}
			terminal.pending_interrupt = 0;
		}

	#pragma endregion

	// Espera a un trabajo en primer plano. Si se detiene queda en la tabla; si termina, avisa de
	// una muerte por señal como bash, lo olvida y devuelve su código. codes, si no es NULL,
	// recibe el código de cada proceso. Al recuperar el terminal, los modos del shell vuelven si
	// el trabajo muere por una señal o con restore_modes (fg); si no, se quedan los que deja, para
	// que valga un stty
	static int wait_foreground(t_job *job, int *codes, int restore_modes) {
		while (job_is_running(job)) {
			if (!jobs_wait_change()) continue;
			// SIGHUP: el terminal se ha cerrado y el shell termina sin esperar más
			if (errno == EINTR && terminal.pending_hangup) shell_hangup();
			if (errno == EINTR) continue;
			mark_lost(job);
		}

		if (codes) {
			int i = 0;
			for (const t_process *process = job->processes; process; process = process->next)
				codes[i++] = status_code(process->status);
		}

		// checkwinsize: tras un trabajo en primer plano, no una sustitución ni en un subshell,
		// LINES y COLUMNS con el tamaño del terminal del control de trabajos, o del de stderr,
		// como en bash
		if (shell.options.checkwinsize && !job->internal && !shell.is_child) {
			int tty = job_control_terminal();
			terminal_size_check((tty >= 0) ? tty : STDERR_FILENO);
		}
		if (job_is_stopped(job)) return (job_stopped(job));

		const t_process *deciding = deciding_process(job);
		int signaled = (deciding && WIFSIGNALED(deciding->status));
		if (job_control_active() && job->pgid) job_control_take_terminal(signaled || restore_modes);

		if (deciding && !job->internal) signal_report(job->processes, deciding, 0);
		job_interrupted(deciding);

		int exit_code = job_exit_code(job);
		int internal = job->internal;
		job_delete(job);
		// Como el final de wait_for de bash: un trabajo, no una sustitución
		if (!internal) jobs_notify_point();
		return (exit_code);
	}

	// Le da el terminal, con los modos que tenía si se detuvo, y lo espera
	int job_wait(t_job *job, int *codes) {
		const struct termios *modes = NULL;

		if (job->has_tmodes) modes = &job->tmodes;
		if (job_control_active() && job->pgid) job_control_give_terminal(job->pgid, modes);
		return (wait_foreground(job, codes, 0));
	}

	// & : $! es el último proceso. En modo interactivo se escribe [n] PID, como bash. Para jobs -n
	// cuenta como cambiado hasta que se lista
	void job_background(t_job *job) {
		job->launching = 0;
		job->foreground = 0;
		job->notified = 0;
		shell.last_background = job_last_pid(job);
		// Los que ya han terminado no pueden ser el anterior, pero el nuevo es el actual aunque ya
		// haya terminado: si no, con la máquina cargada, true & daría [1] en vez de [1]+
		jobs_reap();
		g_starting = job;
		reset_current();
		g_starting = NULL;

		if (shell.interactive && !shell.is_child)
			dprintf(STDERR_FILENO, "[%d] %ld\n", job->number, (long)shell.last_background);
	}

#pragma endregion

#pragma region "Continue"

	// A todo el grupo con control de trabajos, y si no a cada proceso que siga vivo. Devuelve
	// el resultado de killpg, como kill_pid de bash: un grupo que ya no existe da ESRCH
	int job_kill(const t_job *job, int sig) {
		if (job->pgid > 0) return (killpg(job->pgid, sig));
		for (const t_process *process = job->processes; process; process = process->next) {
			if (process->state != PROCESS_DONE) kill(process->pid, sig);
		}
		return (0);
	}

	// fg y bg: lo que estaba detenido sigue. fg escribe la orden, le devuelve sus modos del
	// terminal y lo espera; bg escribe [n]+ orden &
	int job_continue(t_job *job, int foreground) {
		for (t_process *process = job->processes; process; process = process->next) {
			if (process->state == PROCESS_STOPPED) process->state = PROCESS_RUNNING;
		}
		job->notified = 1;

		if (!foreground) {
			jobs_set_current(job);
			t_text out = {0};
			char buffer[32];
			snprintf(buffer, sizeof(buffer), "[%d]%c ", job->number, job_marker(job));
			text_append(&out, buffer, strlen(buffer));
			for (const t_process *process = job->processes; process; process = process->next) {
				if (process != job->processes) text_append(&out, " | ", 3);
				if (process->text) text_append(&out, process->text, strlen(process->text));
			}
			text_append(&out, " &\n", 3);
			size_t len = out.len;
			char *line = text_take(&out);
			if (line) write(STDOUT_FILENO, line, len);
			free(line);
			job_kill(job, SIGCONT);
			return (0);
		}

		t_text out = {0};
		for (const t_process *process = job->processes; process; process = process->next) {
			if (process != job->processes) text_append(&out, " | ", 3);
			if (process->text) text_append(&out, process->text, strlen(process->text));
		}
		text_append_char(&out, '\n');
		size_t len = out.len;
		char *line = text_take(&out);
		if (line) write(STDOUT_FILENO, line, len);
		free(line);

		// Primero el terminal y después SIGCONT: si no, el trabajo podría leer o escribir en el
		// terminal antes de tenerlo y detenerse otra vez con SIGTTIN o SIGTTOU
		job->foreground = 1;
		const struct termios *modes = NULL;
		if (job->has_tmodes) modes = &job->tmodes;
		if (job_control_active() && job->pgid) job_control_give_terminal(job->pgid, modes);
		job_kill(job, SIGCONT);
		if (g_current == job) reset_current();
		// Como start_job de bash: al acabar, el terminal vuelve siempre a los modos de antes de
		// fg. Un trabajo que se detuvo en segundo plano pudo leer los modos del editor de línea
		// (emacs -nw & los lee en el prompt) y dejarlos al salir: sin ISIG, Ctrl+C no haría nada
		return (wait_foreground(job, NULL, 1));
	}

	// Al salir: SIGHUP a todos los trabajos (huponexit o un SIGHUP al shell), o SIGTERM a los
	// detenidos, con SIGCONT para que lo reciban, como bash
	void jobs_hangup(int all) {
		for (t_job *job = g_jobs; job; job = job->next) {
			if (job->no_hangup || job_is_done(job)) continue;
			if (!all && !job_is_stopped(job)) continue;

			int sig = SIGTERM;
			if (all) sig = SIGHUP;
			job_kill(job, sig);
			if (job_is_stopped(job)) job_kill(job, SIGCONT);
		}
	}

	void jobs_terminate_stopped(void) {
		jobs_hangup(0);
	}

#pragma endregion

#pragma region "Find"

	// Los errores de una referencia, como bash: "no such job", o "ambiguous job spec" con el
	// texto sin % ni ?. Sin referencia, el trabajo actual se llama current
	int job_spec_error(const char *builtin, const char *spec, int ambiguous) {
		if (!spec) {
			error_print("%s: current: no such job", builtin);
			return (1);
		}
		if (ambiguous) {
			const char *name = spec;
			if (*name == '%') name++;
			if (*name == '?') name++;
			error_print("%s: %s: ambiguous job spec", builtin, name);
			return (1);
		}
		error_print("%s: %s: no such job", builtin, spec);
		return (1);
	}

	#pragma region "Match"

		// %texto: la orden empieza por el texto. %?texto: lo contiene. Si lo cumplen varios
		// trabajos, la referencia es ambigua
		static t_job *find_by_text(const char *text, int substring, int *ambiguous) {
			t_job	*found = NULL;
			size_t	len = strlen(text);

			for (t_job *job = g_jobs; job; job = job->next) {
				if (job->internal) continue;
				int matches = 0;
				for (const t_process *process = job->processes; process && !matches; process = process->next) {
					if (!process->text) continue;
					if (substring)						matches = (strstr(process->text, text) != NULL);
					else if (process == job->processes)	matches = !strncmp(process->text, text, len);
				}
				if (!matches) continue;
				if (found) {
					*ambiguous = 1;
					return (NULL);
				}
				found = job;
			}
			return (found);
		}

		// Un trabajo detenido por la orden de alguno de sus procesos, para auto_resume, como
		// get_job_by_name de bash: del número más alto al más bajo, el primero que encaje
		t_job *job_find_stopped(const char *name, int match) {
			t_job	*found = NULL;
			size_t	len = strlen(name);

			for (t_job *job = g_jobs; job; job = job->next) {
				if (job->internal || job->launching || !job_is_stopped(job)) continue;
				for (const t_process *process = job->processes; process; process = process->next) {
					if (!process->text) continue;
					int matches = 0;
					if (match == JOB_MATCH_EXACT)			matches = !strncmp(process->text, name, strlen(process->text));
					else if (match == JOB_MATCH_SUBSTRING)	matches = (strcasestr(process->text, name) != NULL);
					else									matches = !strncmp(process->text, name, len);
					if (matches) found = job;
				}
			}
			return (found);
		}

	#pragma endregion

	// Como get_job_spec de bash: con o sin %, %%, %+, %-, un número o un texto. Los trabajos
	// en primer plano no cuentan: como the_pipeline en bash, uno a medio crear no está en la
	// tabla, y una trampa DEBUG entre sus procesos (disown t, fg t) lo liberaría o lo esperaría
	// mientras se crea. ambiguous queda a 1 si varios trabajos encajan
	static t_job *job_found(t_job *job) {
		if (job && (job->launching || job->foreground)) return (NULL);
		return (job);
	}

	t_job *job_find(const char *spec, const char *builtin, int *ambiguous) {
		(void) builtin;
		*ambiguous = 0;
		if (!spec) return (job_found(g_current));
		if (*spec == '%') spec++;

		if (!*spec || !strcmp(spec, "%") || !strcmp(spec, "+")) return (job_found(g_current));
		// Sin anterior, %- es el actual, como en bash
		if (!strcmp(spec, "-") && g_previous) return (job_found(g_previous));
		if (!strcmp(spec, "-")) return (job_found(g_current));

		int digits = 1;
		for (const char *c = spec; *c; ++c) digits &= (*c >= '0' && *c <= '9');
		if (digits) {
			long number = atol(spec);
			if (number <= 0 || number > 1000000) return (NULL);
			return (job_found(job_by_number((int)number)));
		}

		if (*spec == '?') return (job_found(find_by_text(spec + 1, 1, ambiguous)));
		return (job_found(find_by_text(spec, 0, ambiguous)));
	}

#pragma endregion

#pragma region "Exit"

	// Como exit_or_logout de bash: en modo interactivo, con trabajos detenidos (o en marcha con
	// checkjobs) el primer intento de salir avisa y no sale; el segundo seguido, sí. Devuelve 1
	// si no hay que salir. Quien llama ya ha contado su orden en command_count
	int jobs_block_exit(void) {
		if (!shell.interactive || shell.is_child || !job_control_active()) return (0);

		jobs_reap();
		int stopped = jobs_have_stopped();
		int running = (shell.options.checkjobs && jobs_have_running());
		if (!stopped && !running) return (0);
		if (shell.exit_warned && shell.exit_warned == shell.command_count - 1) return (0);

		if (stopped)	dprintf(STDERR_FILENO, "There are stopped jobs.\n");
		else			dprintf(STDERR_FILENO, "There are running jobs.\n");
		if (shell.options.checkjobs) {
			for (t_job *job = g_jobs; job; job = job->next) {
				if (!job->foreground && !job->internal) job_print(job, JOB_FORMAT_STANDARD, STDOUT_FILENO);
			}
		}
		shell.exit_warned = shell.command_count;
		return (1);
	}

#pragma endregion
