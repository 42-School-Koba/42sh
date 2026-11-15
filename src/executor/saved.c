#pragma region "Includes"

	#include "executor/jobs.h"

	#include <stdlib.h>

	// Cuántos estados se recuerdan para un wait posterior. POSIX pide al menos CHILD_MAX; bash
	// guarda los de los procesos en segundo plano que ya ha olvidado
	#define SAVED_STATUS_MAX	1024

#pragma endregion

#pragma region "Variables"

	// El estado de un proceso de un trabajo que ya se ha olvidado. wait PID lo puede volver a
	// pedir y da el mismo código, como en bash, hasta un wait sin argumentos
	typedef struct s_saved_status {
		pid_t					pid;
		int						status;
		struct s_saved_status	*next;
	} t_saved_status;

	static t_saved_status	*g_saved;		// el más reciente primero
	static int				g_saved_count;

#pragma endregion

#pragma region "Saved Status"

	// Los más antiguos se olvidan cuando hay demasiados
	static void saved_trim(void) {
		if (g_saved_count <= SAVED_STATUS_MAX) return;

		t_saved_status *keep = g_saved;
		for (int i = 1; i < SAVED_STATUS_MAX && keep; ++i) keep = keep->next;
		if (!keep) return;

		t_saved_status *drop = keep->next;
		keep->next = NULL;
		while (drop) {
			t_saved_status *next = drop->next;
			free(drop);
			g_saved_count--;
			drop = next;
		}
	}

	void saved_status_add(pid_t pid, int status) {
		t_saved_status *saved = calloc(1, sizeof(t_saved_status));
		if (!saved) return;

		saved->pid = pid;
		saved->status = status;
		saved->next = g_saved;
		g_saved = saved;
		g_saved_count++;
		saved_trim();
	}

	// Devuelve 1 si el PID tiene un estado guardado
	int saved_status_find(pid_t pid, int *status) {
		for (t_saved_status *saved = g_saved; saved; saved = saved->next) {
			if (saved->pid != pid) continue;
			*status = saved->status;
			return (1);
		}
		return (0);
	}

	// wait PID en modo POSIX, como bgp_delete de bash
	void saved_status_delete(pid_t pid) {
		for (t_saved_status **link = &g_saved; *link; link = &(*link)->next) {
			if ((*link)->pid != pid) continue;
			t_saved_status *saved = *link;
			*link = saved->next;
			free(saved);
			g_saved_count--;
			return;
		}
	}

	void saved_status_clear(void) {
		while (g_saved) {
			t_saved_status *next = g_saved->next;
			free(g_saved);
			g_saved = next;
		}
		g_saved_count = 0;
	}

#pragma endregion
