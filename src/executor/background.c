#pragma region "Includes"

	#include "executor/executor.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <errno.h>
	#include <signal.h>
	#include <string.h>
	#include <sys/wait.h>

	// Cuántos procesos terminados se recuerdan para un wait posterior. POSIX pide al menos
	// CHILD_MAX; bash guarda los de los trabajos que no se han notificado
	#define BACKGROUND_DONE_MAX		1024

#pragma endregion

#pragma region "Variables"

	// Un proceso en segundo plano, hasta que wait lo recoge. Hasta el control de trabajos de la
	// etapa 4, un & es un proceso y no un trabajo
	typedef struct s_background {
		pid_t				pid;
		int					status;			// el de waitpid, si ha terminado
		int					done;
		int					pending;		// en marcha al empezar un wait -n
		char				*text;			// la orden, para el aviso de una muerte por señal
		struct s_background	*next;
	} t_background;

	static t_background	*g_background;		// el más antiguo primero
	static int			g_done_count;

#pragma endregion

#pragma region "List"

	static void background_free(t_background *process) {
		free(process->text);
		free(process);
	}

	static void background_remove(t_background *process) {
		for (t_background **link = &g_background; *link; link = &(*link)->next) {
			if (*link != process) continue;
			*link = process->next;
			if (process->done) g_done_count--;
			background_free(process);
			return;
		}
	}

	// Los terminados más antiguos se olvidan cuando hay demasiados
	static void background_trim(void) {
		t_background *process = g_background;

		while (process && g_done_count > BACKGROUND_DONE_MAX) {
			t_background *next = process->next;
			if (process->done) background_remove(process);
			process = next;
		}
	}

	static t_background *background_find(pid_t pid) {
		for (t_background *process = g_background; process; process = process->next) {
			if (process->pid == pid) return (process);
		}
		return (NULL);
	}

	void background_add(pid_t pid, const t_node *node) {
		t_background *process = calloc(1, sizeof(t_background));
		if (!process) return;

		process->pid = pid;
		process->text = node_text(node);

		t_background **link = &g_background;
		while (*link) link = &(*link)->next;
		*link = process;
	}

	// Al salir, y en cada hijo: los procesos del padre no son suyos
	void background_clear(void) {
		while (g_background) {
			t_background *next = g_background->next;
			background_free(g_background);
			g_background = next;
		}
		g_done_count = 0;
	}

	int background_running(void) {
		for (t_background *process = g_background; process; process = process->next) {
			if (!process->done) return (1);
		}
		return (0);
	}

#pragma endregion

#pragma region "Finish"

	// Guarda el estado y avisa como bash si lo ha matado una señal que no sea SIGINT, SIGPIPE ni
	// SIGTERM
	static void background_finish(t_background *process, int status) {
		process->status = status;
		process->done = 1;
		g_done_count++;

		if (WIFSIGNALED(status)) {
			int sig = WTERMSIG(status);
			if (sig != SIGINT && sig != SIGPIPE && sig != SIGTERM) {
				t_child child = { .pid = process->pid, .status = status, .text = process->text };
				signal_report(&child, 1, 0);
			}
		}
	}

	// Recoge sin esperar los que han terminado. Se llama en sitios seguros: después de cada
	// orden y dentro de wait
	void background_reap(void) {
		t_background *process = g_background;

		while (process) {
			t_background	*next = process->next;
			int				status = 0;

			if (!process->done) {
				pid_t result = waitpid(process->pid, &status, WNOHANG);
				if (result == process->pid)							background_finish(process, status);
				else if (result < 0 && errno == ECHILD)				background_finish(process, 0);
			}
			process = next;
		}
		background_trim();
	}

#pragma endregion

#pragma region "Wait"

	// Espera a uno. Un PID que ya se ha esperado se puede volver a esperar y da el mismo código,
	// como en bash, hasta un wait sin argumentos. found queda a 0 si no es un hijo de este shell
	int background_wait(pid_t pid, int *found) {
		t_background *process = background_find(pid);

		*found = (process != NULL);
		if (!process) return (127);

		if (!process->done) {
			int status = 0;
			if (wait_status(pid, &status))	background_finish(process, 0);
			else							background_finish(process, status);
		}
		return (status_code(process->status));
	}

	#pragma region "Any"

		static int is_listed(pid_t pid, const pid_t *pids, int count) {
			if (!count) return (1);
			for (int i = 0; i < count; ++i) {
				if (pids[i] == pid) return (1);
			}
			return (0);
		}

		// Los que seguían en marcha al llamar a wait -n, de la lista o todos sin lista
		static int mark_pending(const pid_t *pids, int count) {
			int pending = 0;

			for (t_background *process = g_background; process; process = process->next) {
				process->pending = (!process->done && is_listed(process->pid, pids, count));
				pending += process->pending;
			}
			return (pending);
		}

		static t_background *find_finished(void) {
			for (t_background *process = g_background; process; process = process->next) {
				if (process->pending && process->done) return (process);
			}
			return (NULL);
		}

	#pragma endregion

	// wait -n: el primero que termine de los que estaban en marcha. Los que ya se habían
	// recogido no cuentan, como en bash, que los da por notificados. Devuelve 127 si no hay
	// ninguno en marcha
	int background_wait_any(const pid_t *pids, int count, pid_t *finished) {
		if (!mark_pending(pids, count)) return (127);

		while (1) {
			background_reap();

			t_background *process = find_finished();
			if (process) {
				*finished = process->pid;
				return (status_code(process->status));
			}

			// Bloquea hasta que termine algún hijo
			int		status = 0;
			pid_t	pid = waitpid(-1, &status, 0);
			if (pid < 0 && errno != EINTR) return (127);
			if (pid > 0) {
				process = background_find(pid);
				if (process && !process->done) background_finish(process, status);
			}
		}
	}

	// wait sin argumentos: todos, y después los olvida
	void background_wait_all(void) {
		for (t_background *process = g_background; process; process = process->next) {
			if (process->done) continue;
			int status = 0;
			if (wait_status(process->pid, &status))	background_finish(process, 0);
			else									background_finish(process, status);
		}
		background_clear();
	}

#pragma endregion
