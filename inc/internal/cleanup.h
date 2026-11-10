#pragma once

#pragma region "Variables"

	#pragma region "Structures"

		// Pila de lo que hay que liberar si el proceso termina en mitad de una orden, como un hijo
		// que sale sin execve o un exit dentro de un eval. Cada nodo vive en la pila de C de quien
		// lo apunta, así que apuntarse nunca falla ni reserva memoria
		typedef struct s_cleanup {
			void				(*release)(void *data);
			void				*data;
			struct s_cleanup	*next;
		} t_cleanup;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	void	cleanup_push(t_cleanup *node, void (*release)(void *data), void *data);
	void	cleanup_pop(t_cleanup *node);
	void	cleanup_run_all(void);

#pragma endregion
