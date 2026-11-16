#pragma region "Includes"

	#define _GNU_SOURCE				// F_GETPIPE_SZ

	#include "executor/executor.h"
	#include "executor/assign.h"
	#include "expansion/expansion.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <errno.h>
	#include <fcntl.h>
	#include <netdb.h>
	#include <limits.h>
	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>
	#include <sys/socket.h>
	#include <sys/stat.h>
	#include <unistd.h>

	// Permisos de los ficheros que crea una redirección, antes de la umask
	#define REDIRECT_MODE		0666

#pragma endregion

// Las redirecciones se aplican de izquierda a derecha sobre los descriptores reales. Con una lista
// para deshacerlas (un builtin, un compuesto o una orden sin comando), antes de tocar cada
// descriptor se guarda una copia a partir del 10, que va al registro de internos, y al terminar
// se restaura. Sin lista (el hijo de un comando externo, o exec sin comando) son permanentes

#pragma region "Undo"

	#pragma region "Release"

		// Cierra las copias sin restaurar nada, como al salir de un hijo
		static void undo_release(void *data) {
			t_redirections *undo = data;

			while (undo->saved) {
				t_saved_fd *entry = undo->saved;
				undo->saved = entry->next;
				fd_guard_pop(&entry->guard);
				if (entry->saved >= 0) close(entry->saved);
				free(entry);
			}
		}

	#pragma endregion

	#pragma region "Begin"

		// La lista va en la pila de limpieza: un exit o un hijo que sale en mitad del comando
		// cierra las copias
		void redirect_begin(t_redirections *undo, int flags) {
			memset(undo, 0, sizeof(t_redirections));
			undo->flags = flags;
			cleanup_push(&undo->cleanup, undo_release, undo);
		}

	#pragma endregion

	#pragma region "Restore"

		// Devuelve cada descriptor a como estaba, en orden inverso al guardado
		void redirect_restore(t_redirections *undo) {
			fflush(stdout);
			fflush(stderr);

			while (undo->saved) {
				t_saved_fd *entry = undo->saved;
				undo->saved = entry->next;
				fd_guard_pop(&entry->guard);

				// Si mientras tanto un descriptor interno ha caído en ese número, se aparta
				fd_make_room(entry->fd);
				if (entry->saved >= 0) {
					dup2(entry->saved, entry->fd);
					close(entry->saved);
				} else
					close(entry->fd);
				free(entry);
			}
			cleanup_pop(&undo->cleanup);
		}

	#pragma endregion

	#pragma region "Keep"

		// exec sin comando: las redirecciones se quedan y las copias sobran
		void redirect_keep(t_redirections *undo) {
			for (const t_saved_fd *entry = undo->saved; entry; entry = entry->next)
				fd_mark_user(entry->fd);
			undo_release(undo);
			cleanup_pop(&undo->cleanup);
		}

	#pragma endregion

	#pragma region "Save"

		// Guarda el estado de fd antes de cambiarlo, una sola vez por lista. Un descriptor cerrado
		// se apunta con -1, y al restaurar se cierra. Con closed se apunta como cerrado aunque ya
		// esté abierto: es uno que acaba de abrir la propia redirección
		static int save_state(t_redirections *undo, int fd, int closed) {
			if (!undo) return (0);
			for (const t_saved_fd *entry = undo->saved; entry; entry = entry->next)
				if (entry->fd == fd) return (0);

			t_saved_fd *entry = calloc(1, sizeof(t_saved_fd));
			if (!entry) {
				error_print_system("redirection error: cannot duplicate fd: %s", strerror(ENOMEM));
				return (1);
			}

			entry->fd = fd;
			entry->saved = -1;
			// Como bash, si no hay descriptores desde FD_INTERNAL_MIN (ulimit -n bajo), el primero
			// libre: el registro de internos lo aparta si el usuario redirige a su número
			if (!closed && fcntl(fd, F_GETFD) != -1) {
				entry->saved = fcntl(fd, F_DUPFD_CLOEXEC, FD_INTERNAL_MIN);
				if (entry->saved < 0) entry->saved = fcntl(fd, F_DUPFD_CLOEXEC, 0);
				if (entry->saved < 0) {
					error_print_system("redirection error: cannot duplicate fd: %s", strerror(errno));
					free(entry);
					return (1);
				}
			}

			fd_guard_push(&entry->guard, &entry->saved);
			entry->next = undo->saved;
			undo->saved = entry;
			return (0);
		}

		static int save_fd(t_redirections *undo, int fd) {
			return (save_state(undo, fd, 0));
		}

		// Para quien cambia un descriptor por su cuenta y lo devuelve con redirect_restore
		int redirect_save(t_redirections *undo, int fd) {
			return (save_fd(undo, fd));
		}

	#pragma endregion

#pragma endregion

#pragma region "Target"

	// El descriptor que cambia la redirección si no se escribe el número
	static int default_fd(t_redir_type type) {
		switch (type) {
			case REDIR_IN:
			case REDIR_IN_OUT:
			case REDIR_HEREDOC:
			case REDIR_HERESTRING:
			case REDIR_DUP_IN:		return (STDIN_FILENO);
			default:				return (STDOUT_FILENO);
		}
	}

	// Antes de tocar fd: se aparta el descriptor interno que pueda haber en ese número y se
	// guarda su estado. Va antes de abrir nada, para que open no reciba justo ese número y
	// parezca que ya estaba abierto
	static int prepare_fd(t_redirections *undo, int fd) {
		if (fd_make_room(fd)) {
			error_print_system("redirection error: cannot duplicate fd: %s", strerror(errno));
			return (1);
		}
		if (!undo) fd_mark_user(fd);
		return (save_fd(undo, fd));
	}

	// Pone source en fd y cierra source
	static int install_fd(int source, int fd) {
		if (source == fd) return (0);

		if (dup2(source, fd) < 0) {
			int error = errno;
			close(source);
			error_print("%d: %s", fd, strerror(error));
			return (1);
		}
		close(source);
		return (0);
	}

#pragma endregion

#pragma region "Content"

	#pragma region "Pipe"

		// Si el texto cabe entero en una tubería, la escritura no puede bloquear. Devuelve el lado
		// de lectura, -1 si no cabe o -2 si falla
		static int content_pipe(const char *data, size_t len) {
			int fds[2];

			if (pipe(fds) < 0) return (-2);

			int capacity = fcntl(fds[1], F_GETPIPE_SZ);
			if (capacity <= 0 || len >= (size_t)capacity) {
				close(fds[0]);
				close(fds[1]);
				return (-1);
			}

			while (len > 0) {
				ssize_t written = write(fds[1], data, len);
				if (written < 0 && errno == EINTR) continue;
				if (written <= 0) {
					close(fds[0]);
					close(fds[1]);
					return (-2);
				}
				data += written;
				len -= written;
			}
			close(fds[1]);
			return (fds[0]);
		}

	#pragma endregion

	#pragma region "File"

		// Si no cabe, un fichero temporal en TMPDIR (o /tmp), creado con O_EXCL y borrado en
		// cuanto se abre para leer, como bash 5.2
		static int content_file(const char *data, size_t len) {
			const char	*directory = variable_scalar_get(shell.env, "TMPDIR");
			struct stat	info;

			if (!directory || !*directory || stat(directory, &info) || !S_ISDIR(info.st_mode)) directory = "/tmp";

			char *path = ft_strjoin(directory, "/42sh-thd.XXXXXX", J_FREE_NONE);
			if (!path) return (-1);

			int fd = mkstemp(path);
			if (fd < 0) {
				free(path);
				return (-1);
			}

			int reader = -1;
			if (!write_all(fd, data, len)) reader = open(path, O_RDONLY);
			int error = errno;
			unlink(path);
			close(fd);
			free(path);
			errno = error;
			return (reader);
		}

	#pragma endregion

	// Un descriptor de lectura con el texto de un heredoc o un here-string
	static int content_fd(const char *data, size_t len) {
		int fd = content_pipe(data, len);
		if (fd >= 0) return (fd);

		fd = content_file(data, len);
		if (fd < 0) error_print("cannot create temp file for here-document: %s", strerror(errno));
		return (fd);
	}

#pragma endregion

#pragma region "Open"

	#pragma region "Noclobber"

		// set -o noclobber: > no sobrescribe un fichero normal que ya existe. Lo demás, como
		// /dev/null, se abre sin truncar
		static int open_noclobber(const char *name) {
			struct stat info;

			if (stat(name, &info) < 0) return (open(name, O_WRONLY | O_CREAT | O_EXCL, REDIRECT_MODE));
			if (S_ISREG(info.st_mode)) {
				errno = EEXIST;
				return (-1);
			}
			return (open(name, O_WRONLY));
		}

	#pragma endregion

	#pragma region "Network"

		// /dev/tcp/máquina/puerto y /dev/udp/máquina/puerto, como netopen.c de bash: una conexión
		// con la primera dirección IPv4 que la acepta. El puerto puede ser un número o un servicio
		static int is_network_path(const char *name) {
			if (strncmp(name, "/dev/tcp/", 9) && strncmp(name, "/dev/udp/", 9)) return (0);
			const char *slash = strchr(name + 9, '/');
			return (slash && slash > name + 9 && slash[1]);
		}

		static int open_network(const char *name) {
			const char		*slash = strchr(name + 9, '/');
			char			*host = ft_strndup(name + 9, slash - name - 9);
			const char		*service = slash + 1;
			struct addrinfo	hints, *addresses = NULL;

			memset(&hints, 0, sizeof(hints));
			hints.ai_family = AF_INET;
			hints.ai_socktype = (name[5] == 't') ? SOCK_STREAM : SOCK_DGRAM;
			int result = getaddrinfo(host, service, &hints, &addresses);
			if (result) {
				error_print("%s: %s", (result == EAI_SERVICE) ? service : host, gai_strerror(result));
				free(host);
				errno = EINVAL;
				return (-1);
			}
			free(host);

			int fd = -1;
			for (struct addrinfo *address = addresses; address; address = address->ai_next) {
				fd = socket(address->ai_family, address->ai_socktype, address->ai_protocol);
				if (fd < 0) {
					if (address->ai_next) continue;
					int error = errno;
					error_print_system("socket: %s", strerror(error));
					errno = error;
					break;
				}
				if (connect(fd, address->ai_addr, address->ai_addrlen) == 0) break;
				int error = errno;
				close(fd);
				fd = -1;
				if (address->ai_next) continue;
				error_print_system("connect: %s", strerror(error));
				errno = error;
			}
			int error = errno;
			freeaddrinfo(addresses);
			errno = error;
			return (fd);
		}

	#pragma endregion

	#pragma region "File"

		// Abre el fichero de la redirección. Sin O_CLOEXEC: si open devuelve justo el descriptor
		// de destino, ese se queda tal cual y lo tiene que heredar el comando
		static int open_target(t_redir_type type, const char *name) {
			int noclobber = shell.options.noclobber;

			if (is_network_path(name)) return (open_network(name));
			switch (type) {
				case REDIR_IN:			return (open(name, O_RDONLY));
				case REDIR_IN_OUT:		return (open(name, O_RDWR | O_CREAT, REDIRECT_MODE));
				case REDIR_APPEND:
				case REDIR_APPEND_ALL:	return (open(name, O_WRONLY | O_CREAT | O_APPEND, REDIRECT_MODE));
				case REDIR_OUT:
				case REDIR_OUT_ALL:		if (noclobber) return (open_noclobber(name));
				__attribute__((fallthrough));
				default:				return (open(name, O_WRONLY | O_CREAT | O_TRUNC, REDIRECT_MODE));
			}
		}

	#pragma endregion

	#pragma region "Name"

		// La palabra de la redirección ya expandida, o NULL con el error avisado
		static char *target_name(const t_redir *redir) {
			int		ambiguous = 0;
			char	*name = expand_target(redir->target, &ambiguous);

			if (!name) return (NULL);
			if (ambiguous) {
				error_print("%s: ambiguous redirect", redir->target->text);
				free(name);
				return (NULL);
			}
			return (name);
		}

		// Abre el fichero y avisa si no puede
		static int open_reporting(t_redir_type type, const char *name) {
			// En modo restringido no se redirige la salida a un fichero, como en bash
			if (shell.restricted && (type != REDIR_IN || is_network_path(name))) {
				error_print("%s: restricted: cannot redirect output", name);
				return (-1);
			}

			int fd = open_target(type, name);

			if (fd < 0 && errno == EEXIST && shell.options.noclobber)	error_print("%s: cannot overwrite existing file", name);
			else if (fd < 0)											error_print("%s: %s", name, strerror(errno));
			return (fd);
		}

	#pragma endregion

#pragma endregion

#pragma region "Source"

	#pragma region "Heredoc"

		// El cuerpo, expandido si el delimitador no llevaba comillas
		static int heredoc_source(const t_redir *redir) {
			const char *body = "";

			if (redir->heredoc && redir->heredoc->body) body = redir->heredoc->body;
			if (!redir->heredoc || !redir->heredoc->expand) return (content_fd(body, strlen(body)));

			char *expanded = expand_heredoc(body);
			if (!expanded) return (-1);

			int fd = content_fd(expanded, strlen(expanded));
			free(expanded);
			return (fd);
		}

		// <<< palabra: la palabra expandida sin dividir, como en bash desde 4.4, y un salto de línea
		static int herestring_source(const t_redir *redir) {
			char *text = expand_string(redir->target);
			if (!text) return (-1);

			text = ft_strjoin(text, "\n", J_FREE_VAL_1);
			if (!text) return (-1);

			int fd = content_fd(text, strlen(text));
			free(text);
			return (fd);
		}

	#pragma endregion

	#pragma region "Dup"

		// Un descriptor del usuario abierto. Los internos del shell no cuentan, como en bash
		static int is_user_fd(int fd) {
			return (fd >= 0 && !fd_is_internal(fd) && fcntl(fd, F_GETFD) != -1);
		}

		// Como bash: con el número escrito (>&7, 3>&7-) sale ese número, y con una expansión, la
		// palabra (>&$x) o, si hay número delante, el de la izquierda (2>&$x da 2)
		static int bad_descriptor(const t_redir *redir, int fd) {
			if (redir->dup_kind != DUP_WORD)	error_print("%d: %s", fd, strerror(EBADF));
			else if (redir->fd >= 0)			error_print("%d: %s", redir->fd, strerror(EBADF));
			else								error_print("%s: %s", redir->target->text, strerror(EBADF));
			return (1);
		}

		// Decide qué es el destino de <& o >& escrito con expansiones: un número, un - o, en >&
		// sin número delante, un fichero para stdout y stderr. Devuelve 1 si es un
		// fichero, 0 si es un descriptor y -1 si hay error
		static int resolve_dup_word(const t_redir *redir, t_dup_kind *kind, int *fd, char **name) {
			int		ambiguous = 0;
			char	*text = expand_target(redir->target, &ambiguous);
			if (!text) return (-1);

			size_t len = strlen(text);
			size_t digits = 0;
			while (digits < len && text[digits] >= '0' && text[digits] <= '9') digits++;

			if (!ambiguous && !strcmp(text, "-")) {
				*kind = DUP_CLOSE;
				free(text);
				return (0);
			}
			// Solo un número entero: con x=1-, >&$x es un fichero llamado 1-, como en bash
			if (!ambiguous && digits && digits <= 9 && digits == len) {
				*kind = DUP_FD;
				*fd = atoi(text);
				free(text);
				return (0);
			}
			if (!ambiguous && redir->type == REDIR_DUP_OUT && redir->fd < 0 && !redir->fd_variable) {
				*name = text;
				return (1);
			}

			error_print("%s: ambiguous redirect", redir->target->text);
			free(text);
			return (-1);
		}

	#pragma endregion

#pragma endregion

#pragma region "Variable"

	#pragma region "Read"

		// {var}>&-: el descriptor que guarda la variable
		// {a[i]}>&-: un elemento, que se lee como ${a[i]}, con el índice expandido
		static char *variable_value(const char *name) {
			if (!strchr(name, '[')) {
				const char *value = variable_scalar_get(shell.env, name);
				return ((value) ? ft_strdup(value) : NULL);
			}
			char *text = ft_strjoin_sep("${", name, "}", J_FREE_NONE);
			if (!text) return (NULL);
			int exit_code = shell.exit_code;
			char *value = expand_text(text, strlen(text), SEGMENT_DOUBLE, 0);
			shell.exit_code = exit_code;
			free(text);
			return (value);
		}

		static int variable_fd(const t_redir *redir) {
			char *value = variable_value(redir->fd_variable);

			if (value && *value) {
				char *end = NULL;
				errno = 0;
				long fd = strtol(value, &end, 10);
				if (!*end && !errno && fd >= 0 && fd <= INT_MAX) return (free(value), (int)fd);
			}
			free(value);

			error_print("%s: ambiguous redirect", redir->fd_variable);
			return (-1);
		}

	#pragma endregion

	#pragma region "Assign"

		// {var}>f: el fichero va a un descriptor libre a partir del 10 y su número a la variable.
		// En una orden sin comando no se asigna y se cierra al terminar, como en bash
		static int install_variable(const t_redir *redir, t_redirections *undo, int source, int close_source) {
			int fd = fcntl(source, F_DUPFD, FD_INTERNAL_MIN);
			int error = errno;

			if (close_source) close(source);
			if (fd < 0) {
				error_print_system("redirection error: cannot duplicate fd: %s", strerror(error));
				return (1);
			}

			if (undo && (undo->flags & REDIRECT_NULL_COMMAND)) {
				if (!save_state(undo, fd, 1)) return (0);
				close(fd);
				return (1);
			}

			fd_mark_user(fd);
			char number[16];
			snprintf(number, sizeof(number), "%d", fd);
			if (strchr(redir->fd_variable, '[')) {
				// Un elemento se asigna como con declare, con su índice expandido
				char *text = ft_strjoin_sep(redir->fd_variable, "=", number, J_FREE_NONE);
				int failed = (!text || assign_text(text, NULL, ASSIGN_EXPAND_KEY, 0, 0) != 0);
				free(text);
				if (failed) {
					error_print("%s: cannot assign fd to variable", redir->fd_variable);
					close(fd);
					return (1);
				}
			} else if (variable_scalar_set(shell.env, redir->fd_variable, number, 0, 0, 0)) {
				if (shell.error == E_VAR_READONLY) error_print("%s: readonly variable", redir->fd_variable);
				error_print("%s: cannot assign fd to variable", redir->fd_variable);
				close(fd);
				return (1);
			}
			// Con varredir_close, como en bash, se cierra al terminar la orden: se apunta como un
			// descriptor que estaba cerrado. exec sin comando conserva las redirecciones igual
			if (undo && shell.options.varredir_close) return (save_state(undo, fd, 1));
			return (0);
		}

	#pragma endregion

	#pragma region "Close"

		static int close_variable(const t_redir *redir, t_redirections *undo) {
			int fd = variable_fd(redir);
			if (fd < 0) return (1);

			if (undo && (undo->flags & REDIRECT_NULL_COMMAND) && prepare_fd(undo, fd)) return (1);
			if (!fd_is_internal(fd)) close(fd);
			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Apply"

	#pragma region "Dup"

		// <& y >&: duplica, cierra o mueve un descriptor. Si el destino resulta ser un fichero,
		// se abre como &>
		static int apply_dup(const t_redir *redir, t_redirections *undo, int fd);
		static int apply_file(const t_redir *redir, t_redirections *undo, int fd, t_redir_type type, const char *name);

		static int apply_dup(const t_redir *redir, t_redirections *undo, int fd) {
			t_dup_kind	kind = redir->dup_kind;
			int			source = redir->dup_fd;

			if (kind == DUP_WORD) {
				char	*name = NULL;
				int		resolved = resolve_dup_word(redir, &kind, &source, &name);

				if (resolved < 0) return (1);
				if (resolved > 0) {
					int failed = apply_file(redir, undo, fd, REDIR_OUT_ALL, name);
					free(name);
					return (failed);
				}
			}

			if (kind == DUP_CLOSE) {
				if (redir->fd_variable) return (close_variable(redir, undo));
				if (prepare_fd(undo, fd)) return (1);
				close(fd);
				return (0);
			}

			if (!is_user_fd(source)) return (bad_descriptor(redir, source));
			if (redir->fd_variable) return (install_variable(redir, undo, source, kind == DUP_MOVE));
			if (source == fd) return (0);
			if (prepare_fd(undo, fd)) return (1);
			if (dup2(source, fd) < 0) return (bad_descriptor(redir, source));

			// n>&m-: m se cierra después de copiarlo, y en un builtin se restaura al terminar
			if (kind == DUP_MOVE) {
				if (prepare_fd(undo, source)) return (1);
				close(source);
			}
			return (0);
		}

	#pragma endregion

	#pragma region "File"

		// Un fichero ya abierto (o un texto de heredoc) que va a fd, o a stdout y stderr en &>.
		// name es el nombre ya expandido, o NULL para expandir la palabra de la redirección
		static int apply_file(const t_redir *redir, t_redirections *undo, int fd, t_redir_type type, const char *name) {
			int both = (type == REDIR_OUT_ALL || type == REDIR_APPEND_ALL);

			if (!redir->fd_variable) {
				if (prepare_fd(undo, both ? STDOUT_FILENO : fd)) return (1);
				if (both && prepare_fd(undo, STDERR_FILENO)) return (1);
			}

			int source = -1;
			if (type == REDIR_HEREDOC)			source = heredoc_source(redir);
			else if (type == REDIR_HERESTRING)	source = herestring_source(redir);
			else if (name)						source = open_reporting(type, name);
			else {
				char *expanded = target_name(redir);
				if (!expanded) return (1);
				source = open_reporting(type, expanded);
				free(expanded);
			}
			if (source < 0) return (1);

			if (redir->fd_variable) return (install_variable(redir, undo, source, 1));
			if (!both) return (install_fd(source, fd));

			// &>f: stdout al fichero y stderr copia de stdout
			if (install_fd(source, STDOUT_FILENO)) return (1);
			if (dup2(STDOUT_FILENO, STDERR_FILENO) < 0) {
				error_print("%d: %s", STDERR_FILENO, strerror(errno));
				return (1);
			}
			return (0);
		}

	#pragma endregion

	#pragma region "One"

		static int apply_one(const t_redir *redir, t_redirections *undo) {
			int fd = redir->fd;
			if (fd < 0) fd = default_fd(redir->type);

			switch (redir->type) {
				case REDIR_DUP_IN:
				case REDIR_DUP_OUT:	return (apply_dup(redir, undo, fd));
				default:			return (apply_file(redir, undo, fd, redir->type, NULL));
			}
		}

	#pragma endregion

	#pragma region "Apply"

		// Aplica las redirecciones en orden. Con undo, lo que cambian se restaura con
		// redirect_restore, también si una falla a mitad; sin undo son permanentes. Devuelve 1 si
		// alguna falla, con el error ya avisado
		int redirect_apply(const t_redir *redirs, t_redirections *undo) {
			fflush(stdout);
			fflush(stderr);

			for (const t_redir *redir = redirs; redir; redir = redir->next) {
				if (redir->line > 0) shell.lineno = redir->line;
				if (apply_one(redir, undo)) return (1);
			}
			return (0);
		}

	#pragma endregion

#pragma endregion
