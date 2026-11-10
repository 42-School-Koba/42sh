#pragma region "Includes"

	#include "internal/cleanup.h"

	#include <stddef.h>

#pragma endregion

#pragma region "Variables"

	static t_cleanup *g_cleanup;

#pragma endregion

#pragma region "Push"

	void cleanup_push(t_cleanup *node, void (*release)(void *data), void *data) {
		node->release = release;
		node->data = data;
		node->next = g_cleanup;
		g_cleanup = node;
	}

#pragma endregion

#pragma region "Pop"

	// Quita el nodo sin liberar nada: quien lo apuntó ya ha terminado con sus datos.
	// Casi siempre es el de arriba, pero se busca por si algún marco no siguió el orden
	void cleanup_pop(t_cleanup *node) {
		for (t_cleanup **link = &g_cleanup; *link; link = &(*link)->next) {
			if (*link == node) {
				*link = node->next;
				return;
			}
		}
	}

#pragma endregion

#pragma region "Run All"

	// Libera todo lo apuntado, del más interno al más externo
	void cleanup_run_all(void) {
		while (g_cleanup) {
			t_cleanup *node = g_cleanup;
			g_cleanup = node->next;
			if (node->release) node->release(node->data);
		}
	}

#pragma endregion
