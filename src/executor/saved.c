#pragma region "Includes"

	#include "executor/jobs.h"
	#include "internal/shell.h"

	#include <errno.h>
	#include <stdlib.h>
	#include <string.h>
	#include <unistd.h>

	// Como bgpids de bash: un búfer circular que empieza con 512 huecos y crece al doble hasta
	// tener al menos CHILD_MAX, sin pasar de 32768. POSIX pide recordar al menos los últimos
	// CHILD_MAX procesos
	#define SAVED_INITIAL		512
	#define SAVED_MAXIMUM		32768
	#define SAVED_DEFAULT		4096

#pragma endregion

#pragma region "Variables"

	// El estado de un proceso de un trabajo que ya se ha olvidado. wait PID lo puede volver a
	// pedir y da el mismo código, como en bash, hasta un wait sin argumentos. Un hueco libre o
	// borrado tiene el PID a 0
	typedef struct s_saved_status {
		pid_t	pid;
		int		status;
	} t_saved_status;

	static t_saved_status	*g_saved;
	static int				g_capacity;
	static int				g_head;			// el hueco del siguiente

#pragma endregion

#pragma region "Limit"

	// Cuántos procesos hay que recordar, como set_maxchild de bash: CHILD_MAX, como mínimo el
	// límite del sistema (sysconf, leído una vez) y como máximo 32768 si lo supera
	static int saved_limit(void) {
		static long	system_limit = -1;

		if (system_limit < 0) {
			errno = 0;
			system_limit = sysconf(_SC_CHILD_MAX);
			if (system_limit < 0 && !errno) system_limit = SAVED_MAXIMUM;
			if (system_limit < 0) system_limit = SAVED_DEFAULT;
		}

		const char	*value = variable_scalar_get(shell.env, "CHILD_MAX");
		long		limit = 0;
		shell.error = 0;
		if (value && *value) limit = strtol(value, NULL, 10);
		if (limit < system_limit)		limit = system_limit;
		else if (limit > SAVED_MAXIMUM)	limit = SAVED_MAXIMUM;
		return ((int)limit);
	}

	// Crece al doble hasta llegar al límite, sin pasar de 32768, como bgp_resize. Los guardados
	// pasan al principio, del más antiguo al más nuevo
	static void saved_grow(void) {
		long	limit = saved_limit();
		int		capacity = (g_capacity) ? g_capacity : SAVED_INITIAL;

		while (capacity < limit && capacity < SAVED_MAXIMUM) capacity <<= 1;
		if (capacity > SAVED_MAXIMUM) capacity = SAVED_MAXIMUM;
		if (g_saved && capacity <= g_capacity) return;

		t_saved_status *grown = calloc(capacity, sizeof(t_saved_status));
		for (int i = 0; i < g_capacity; ++i) grown[i] = g_saved[(g_head + i) % g_capacity];
		free(g_saved);
		g_head = g_capacity;
		g_saved = grown;
		g_capacity = capacity;
	}

#pragma endregion

#pragma region "Saved Status"

	// En el hueco siguiente; lleno, se pisa el más antiguo
	void saved_status_add(pid_t pid, int status) {
		if (!g_saved || g_capacity < saved_limit()) saved_grow();
		if (g_head >= g_capacity) g_head = 0;

		g_saved[g_head].pid = pid;
		g_saved[g_head].status = status;
		g_head++;
	}

	// Devuelve 1 si el PID tiene un estado guardado: el más reciente, si hay varios
	int saved_status_find(pid_t pid, int *status) {
		for (int i = 1; g_saved && pid > 0 && i <= g_capacity; ++i) {
			const t_saved_status *saved = &g_saved[(g_head - i + g_capacity) % g_capacity];
			if (saved->pid != pid) continue;
			*status = saved->status;
			return (1);
		}
		return (0);
	}

	// wait PID en modo POSIX, como bgp_delete de bash
	void saved_status_delete(pid_t pid) {
		for (int i = 1; g_saved && pid > 0 && i <= g_capacity; ++i) {
			t_saved_status *saved = &g_saved[(g_head - i + g_capacity) % g_capacity];
			if (saved->pid != pid) continue;
			saved->pid = 0;
			return;
		}
	}

	void saved_status_clear(void) {
		free(g_saved);
		g_saved = NULL;
		g_capacity = g_head = 0;
	}

#pragma endregion
