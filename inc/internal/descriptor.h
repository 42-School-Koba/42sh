#pragma once

#pragma region "Variables"

	#pragma region "Defines"

		// Los descriptores del shell van a partir de aquí, como en bash: del 0 al 9 son del usuario
		#define FD_INTERNAL_MIN		10
		// Los que duran mucho, como el fichero de un script, van lo más alto posible hasta aquí
		#define FD_INTERNAL_HIGH	255
		// Hasta dónde se apuntan los descriptores que abre el usuario, para cerrarlos al salir
		#define FD_USER_TRACKED		4096

	#pragma endregion

	#pragma region "Structures"

		// Descriptor que el shell usa por su cuenta: las copias de la entrada y salidas estándar,
		// el fichero de un script o los guardados por una redirección. Cada nodo vive en la memoria
		// de quien lo apunta, así que apuntarse nunca falla ni reserva memoria. fd apunta a donde
		// el dueño guarda el número, para poder cambiarlo si hay que apartarlo
		typedef struct s_fd_guard {
			int					*fd;
			struct s_fd_guard	*next;
		} t_fd_guard;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	int		fd_move_high(int fd);
	int		fd_move_below(int fd, int limit);
	int		fd_guard_push(t_fd_guard *guard, int *fd);
	void	fd_guard_pop(t_fd_guard *guard);
	int		fd_is_internal(int fd);
	int		fd_make_room(int fd);
	void	fd_close_internal(void);
	void	fd_mark_user(int fd);
	void	fd_close_user(void);

#pragma endregion
