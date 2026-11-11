#pragma region "Includes"

	#include "internal/descriptor.h"

	#include <errno.h>
	#include <fcntl.h>
	#include <stddef.h>
	#include <unistd.h>

#pragma endregion

#pragma region "Variables"

	static t_fd_guard *g_guards;

#pragma endregion

#pragma region "Move"

	// Lleva el descriptor a otro número a partir del 10, con FD_CLOEXEC para que ningún hijo lo
	// herede. Devuelve el número nuevo, o -1 sin tocar el original si no hay sitio
	static int fd_move_up(int fd) {
		int moved = fcntl(fd, F_DUPFD_CLOEXEC, FD_INTERNAL_MIN);

		if (moved < 0) return (-1);
		close(fd);
		return (moved);
	}

#pragma endregion

#pragma region "Move High"

	// Lleva el descriptor al número libre más alto hasta el 255, como bash con el fichero de un
	// script: así no ocupa el 10, que es el primero que reciben {var}>f y las copias de las
	// redirecciones. Devuelve el número nuevo, o el mismo si no hay sitio
	int fd_move_high(int fd) {
		long limit = sysconf(_SC_OPEN_MAX);
		int highest = FD_INTERNAL_HIGH;

		if (limit > 0 && limit - 1 < highest) highest = (int)limit - 1;
		for (int candidate = highest; candidate >= FD_INTERNAL_MIN; --candidate) {
			if (candidate == fd) return (fd);
			if (fcntl(candidate, F_GETFD) != -1 || errno != EBADF) continue;

			int moved = fcntl(fd, F_DUPFD_CLOEXEC, candidate);
			if (moved < 0) return (fd);
			close(fd);
			return (moved);
		}
		return (fd);
	}

#pragma endregion

#pragma region "Below"

	// Al número libre más alto por debajo de limit, como move_to_high_fd de bash: el coproceso
	// queda en el 63 y el 60, y una sustitución de procesos en /dev/fd/63, 62... Sin cerrar al
	// hacer exec: son para el comando. Si no hay ninguno libre, se queda donde está
	int fd_move_below(int fd, int limit) {
		for (int candidate = limit - 1; candidate > fd; --candidate) {
			if (fcntl(candidate, F_GETFD) != -1 || errno != EBADF) continue;
			int moved = fcntl(fd, F_DUPFD, candidate);
			if (moved < 0) return (fd);
			close(fd);
			return (moved);
		}
		return (fd);
	}

#pragma endregion

#pragma region "Push"

	// Apunta un descriptor interno. Si está por debajo del 10 se aparta a partir de ahí, y si no,
	// solo se marca FD_CLOEXEC. Devuelve el número con el que queda
	int fd_guard_push(t_fd_guard *guard, int *fd) {
		guard->fd = fd;
		guard->next = g_guards;
		g_guards = guard;

		if (*fd < 0) return (*fd);
		if (*fd < FD_INTERNAL_MIN) {
			int moved = fd_move_up(*fd);
			if (moved >= 0) *fd = moved;
		} else
			fcntl(*fd, F_SETFD, FD_CLOEXEC);
		return (*fd);
	}

#pragma endregion

#pragma region "Pop"

	// Quita el nodo sin cerrar nada: el dueño cierra su descriptor
	void fd_guard_pop(t_fd_guard *guard) {
		for (t_fd_guard **link = &g_guards; *link; link = &(*link)->next) {
			if (*link == guard) {
				*link = guard->next;
				return;
			}
		}
	}

#pragma endregion

#pragma region "Is Internal"

	int fd_is_internal(int fd) {
		if (fd < 0) return (0);

		for (const t_fd_guard *guard = g_guards; guard; guard = guard->next)
			if (*guard->fd == fd) return (1);
		return (0);
	}

#pragma endregion

#pragma region "Make Room"

	// El usuario va a usar este número: si es de un descriptor interno, ese se aparta a otro.
	// Devuelve -1 con errno si no se puede
	int fd_make_room(int fd) {
		for (t_fd_guard *guard = g_guards; guard; guard = guard->next) {
			if (*guard->fd != fd) continue;

			int moved = fd_move_up(fd);
			if (moved < 0) return (-1);
			*guard->fd = moved;
			return (0);
		}
		return (0);
	}

#pragma endregion

#pragma region "Close Internal"

	// Al salir del shell, o de un hijo que no hace execve: valgrind con --track-fds cuenta los
	// descriptores que quedan abiertos
	void fd_close_internal(void) {
		int saved_errno = errno;

		while (g_guards) {
			t_fd_guard *guard = g_guards;
			g_guards = guard->next;
			if (*guard->fd >= 0) close(*guard->fd);
			*guard->fd = -1;
		}
		errno = saved_errno;
	}

#pragma endregion

#pragma region "User"

	// Descriptores que han dejado abiertos las redirecciones permanentes: exec sin comando,
	// {var}>f y las del hijo de un comando externo. Al salir se cierran, porque valgrind con
	// --track-fds los cuenta como abiertos. Solo esos: cerrar todos se llevaría también los
	// heredados, como el informe del propio valgrind
	static unsigned char g_user_fds[FD_USER_TRACKED / 8];

	void fd_mark_user(int fd) {
		if (fd <= STDERR_FILENO || fd >= FD_USER_TRACKED) return;
		g_user_fds[fd / 8] |= (unsigned char)(1 << (fd % 8));
	}

	void fd_close_user(void) {
		int saved_errno = errno;

		for (int fd = STDERR_FILENO + 1; fd < FD_USER_TRACKED; ++fd) {
			if (!(g_user_fds[fd / 8] & (1 << (fd % 8)))) continue;
			if (!fd_is_internal(fd)) close(fd);
			g_user_fds[fd / 8] &= (unsigned char)~(1 << (fd % 8));
		}
		errno = saved_errno;
	}

#pragma endregion
