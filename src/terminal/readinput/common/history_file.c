#pragma region "Includes"

	#include "terminal/readinput/history.h"
	#include "utils/utils.h"

	#include <errno.h>
	#include <fcntl.h>
	#include <limits.h>
	#include <stdlib.h>
	#include <string.h>
	#include <sys/file.h>
	#include <sys/stat.h>
	#include <time.h>
	#include <unistd.h>

#pragma endregion

#pragma region "Information"

	// El fichero del historial, que pueden compartir varias sesiones a la vez.
	//
	// Formato: cada entrada es `marca\x1Flongitud\x1Forden\n`, con la marca de tiempo en segundos y la
	// longitud en bytes de la orden, que puede tener saltos de línea. También se lee el de bash: una
	// línea `#marca` da la marca de la orden siguiente, y una línea sin nada más es una orden. Una
	// entrada sin marca toma la de la anterior, para que el fichero siga ordenado.
	//
	// Escritura: bajo flock y con reemplazo atómico. El bloqueo se toma sobre el propio fichero; como
	// otra sesión puede haberlo reemplazado mientras se esperaba, tras bloquear se comprueba que el
	// descriptor sigue siendo el de la ruta, y si no se vuelve a abrir. Lo nuevo se escribe en un
	// temporal del mismo directorio, que se renombra encima: un corte o un disco lleno dejan el
	// fichero de antes, nunca uno a medias. Si el directorio no deja crear el temporal, se reescribe
	// en su sitio, aún bajo el bloqueo. Lo que no es un fichero normal (/dev/null) se escribe tal cual.

	#define OPEN_ATTEMPTS	1000		// veces que se vuelve a abrir si otra sesión reemplazó el fichero

#pragma endregion

#pragma region "List"

	// Añade una entrada a la lista, que se queda la línea
	int hist_list_push(t_hist_list *list, char *line, time_t timestamp) {
		if (!list || !line) return (free(line), 1);

		if (list->count == list->capacity) {
			size_t capacity = (list->capacity) ? list->capacity * 2 : 64;
			HIST_ENTRY *entries = realloc(list->entries, capacity * sizeof(HIST_ENTRY));
			if (!entries) return (free(line), 1);
			list->entries = entries;
			list->capacity = capacity;
		}

		HIST_ENTRY *entry = &list->entries[list->count++];
		entry->line = line;
		entry->length = strlen(line);
		entry->timestamp = timestamp;
		entry->saved = 1;

		return (0);
	}

	void hist_list_free(t_hist_list *list) {
		if (!list) return;

		for (size_t i = 0; i < list->count; ++i) free(list->entries[i].line);
		free(list->entries);
		list->entries = NULL;
		list->count = list->capacity = 0;
	}

#pragma endregion

#pragma region "Parse"

	// Lee un número de hasta 18 cifras que acaba en el separador. Devuelve lo leído, o 0 si no lo es
	static size_t parse_field(const char *text, size_t len, long long *value) {
		size_t i = 0;

		*value = 0;
		while (i < len && i < 18 && text[i] >= '0' && text[i] <= '9') *value = *value * 10 + (text[i++] - '0');
		if (!i || i >= len || text[i] != '\x1F') return (0);

		return (i + 1);
	}

	// Separa la cabecera `marca\x1Flongitud\x1F` (o solo `longitud\x1F`) de una línea. Devuelve
	// el tamaño de la cabecera, o 0 si la línea no la tiene
	static size_t parse_header(const char *line, size_t len, time_t *timestamp, size_t *length) {
		long long first, second;

		size_t first_size = parse_field(line, len, &first);
		if (!first_size) return (0);

		size_t second_size = parse_field(line + first_size, len - first_size, &second);
		if (second_size) {
			*timestamp = (time_t)first;
			*length = (size_t)second;
			return (first_size + second_size);
		}

		*timestamp = 0;
		*length = (size_t)first;
		return (first_size);
	}

	// Una línea `#marca` del formato de bash
	static int is_bash_timestamp(const char *line, size_t len, time_t *timestamp) {
		if (len < 2 || len > 19 || line[0] != '#') return (0);

		long long value = 0;
		for (size_t i = 1; i < len; ++i) {
			if (line[i] < '0' || line[i] > '9') return (0);
			value = value * 10 + (line[i] - '0');
		}
		*timestamp = (time_t)value;

		return (1);
	}

	// Copia un trozo del contenido, que no acaba en nulo
	static char *copy_text(const char *text, size_t len) {
		char *copy = malloc(len + 1);
		if (!copy) return (NULL);

		memcpy(copy, text, len);
		copy[len] = '\0';

		return (copy);
	}

	static int is_blank(const char *text) {
		while (*text == ' ' || *text == '\t' || *text == '\n') text++;
		return (*text == '\0');
	}

	// Convierte el contenido del fichero en entradas
	static int parse_data(const char *data, size_t size, t_hist_list *list) {
		size_t	pos = 0;
		time_t	last_timestamp = 0, pending_timestamp = 0;

		while (pos < size) {
			const char	*line = data + pos;
			const char	*newline = memchr(line, '\n', size - pos);
			size_t		line_len = (newline) ? (size_t)(newline - line) : size - pos;
			time_t		timestamp = 0;
			size_t		length = 0;
			char		*command = NULL;

			size_t header = parse_header(line, line_len, &timestamp, &length);
			if (header) {
				// La orden ocupa `length` bytes tras la cabecera, aunque tenga saltos de línea
				size_t start = pos + header;
				if (length > size - start) length = size - start;
				command = copy_text(data + start, length);
				pos = start + length;
				if (pos < size && data[pos] == '\n') pos++;
			} else if (is_bash_timestamp(line, line_len, &pending_timestamp)) {
				pos += line_len + 1;
				continue;
			} else {
				command = copy_text(line, line_len);
				timestamp = pending_timestamp;
				pos += line_len + 1;
			}
			pending_timestamp = 0;

			if (!command) return (1);
			if (!*command || is_blank(command)) { free(command); continue; }

			if (!timestamp) timestamp = last_timestamp;
			last_timestamp = timestamp;
			if (hist_list_push(list, command, timestamp)) return (1);
		}

		return (0);
	}

	// Lee el descriptor entero desde el principio
	static int read_all(int fd, t_hist_list *list) {
		size_t	size = 0, capacity = 4096;
		char	*data = malloc(capacity);
		if (!data) return (1);

		while (1) {
			if (size == capacity) {
				char *bigger = realloc(data, capacity * 2);
				if (!bigger) return (free(data), 1);
				data = bigger;
				capacity *= 2;
			}
			ssize_t bytes = read(fd, data + size, capacity - size);
			if (bytes < 0 && errno == EINTR) continue;
			if (bytes < 0) return (free(data), 1);
			if (bytes == 0) break;
			size += (size_t)bytes;
		}

		int result = parse_data(data, size, list);
		free(data);

		return (result);
	}

#pragma endregion

#pragma region "Load"

	// Lee el fichero sin bloquearlo: como se reemplaza de forma atómica, nunca está a medias
	int hist_file_load(const char *path, t_hist_list *list) {
		if (!path || !*path || !list) return (1);

		int fd = open(path, O_RDONLY | O_CLOEXEC);
		if (fd < 0) return (1);

		int result = read_all(fd, list);
		close(fd);

		return (result);
	}

#pragma endregion

#pragma region "Lock"

	// Espera el bloqueo exclusivo. Bloqueante y no por sondeo: con muchas sesiones a la vez, el
	// sondeo deja a alguna sin turno, y el núcleo los da en orden. Quien lo tiene lo suelta enseguida
	static int wait_lock(int fd) {
		while (flock(fd, LOCK_EX)) {
			if (errno != EINTR) return (1);
		}

		return (0);
	}

	// La ruta en la que se escribe: la de destino si es un enlace simbólico, como bash, para no
	// reemplazar el enlace por un fichero
	static void target_path(const char *path, char *resolved) {
		struct stat info;

		if (!lstat(path, &info) && S_ISLNK(info.st_mode) && realpath(path, resolved)) return;
		strncpy(resolved, path, PATH_MAX - 1);
		resolved[PATH_MAX - 1] = '\0';
	}

	// Abre y bloquea el fichero (lo crea si no existe) y lee lo que tiene. Si no es un fichero
	// normal, ni se bloquea ni se lee
	int hist_file_lock(const char *path, t_hist_lock *lock, t_hist_list *list) {
		if (!path || !*path || !lock) return (1);

		lock->fd = -1;
		lock->regular = 1;
		target_path(path, lock->path);

		struct stat current;
		if (!stat(lock->path, &current) && !S_ISREG(current.st_mode)) {
			lock->regular = 0;
			lock->fd = open(lock->path, O_WRONLY | O_CLOEXEC);
			return (lock->fd < 0);
		}

		for (int attempt = 0; attempt < OPEN_ATTEMPTS; ++attempt) {
			int fd = open(lock->path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
			if (fd < 0) return (1);
			if (wait_lock(fd)) return (close(fd), 1);

			// Otra sesión pudo reemplazarlo mientras se esperaba: el bloqueo sería de un fichero viejo
			struct stat opened;
			if (fstat(fd, &opened) || stat(lock->path, &current) || (opened.st_dev == current.st_dev && opened.st_ino == current.st_ino)) {
				lock->fd = fd;
				lock->mode = opened.st_mode & 07777;
				if (list && read_all(fd, list)) return (hist_file_unlock(lock), 1);
				return (0);
			}
			close(fd);
		}

		return (1);
	}

	void hist_file_unlock(t_hist_lock *lock) {
		if (!lock || lock->fd < 0) return;

		close(lock->fd);
		lock->fd = -1;
	}

#pragma endregion

#pragma region "Store"

	#pragma region "Format"

		typedef struct s_buffer {
			char	*data;
			size_t	size;
			size_t	capacity;
		}	t_buffer;

		static int buffer_append(t_buffer *buffer, const char *text, size_t len) {
			if (buffer->size + len > buffer->capacity) {
				size_t capacity = (buffer->capacity) ? buffer->capacity : 4096;
				while (capacity < buffer->size + len) capacity *= 2;
				char *data = realloc(buffer->data, capacity);
				if (!data) return (1);
				buffer->data = data;
				buffer->capacity = capacity;
			}
			memcpy(buffer->data + buffer->size, text, len);
			buffer->size += len;

			return (0);
		}

		// El texto del fichero con las entradas, en el formato propio
		static int format_entries(HIST_ENTRY *const *entries, size_t count, t_buffer *buffer) {
			char header[64];

			for (size_t i = 0; i < count; ++i) {
				const HIST_ENTRY *entry = entries[i];
				if (!entry || !entry->line) continue;

				size_t len = strlen(entry->line);
				int header_len;
				if (entry->timestamp > 0)	header_len = snprintf(header, sizeof(header), "%lld\x1F%zu\x1F", (long long)entry->timestamp, len);
				else						header_len = snprintf(header, sizeof(header), "%zu\x1F", len);

				if (buffer_append(buffer, header, (size_t)header_len))	return (1);
				if (buffer_append(buffer, entry->line, len))			return (1);
				if (buffer_append(buffer, "\n", 1))						return (1);
			}

			return (0);
		}

	#pragma endregion

	#pragma region "Replace"

		// Escribe en un temporal junto al fichero y lo renombra encima
		static int replace_file(t_hist_lock *lock, const t_buffer *buffer) {
			char temporary[PATH_MAX + 16];
			snprintf(temporary, sizeof(temporary), "%s.XXXXXX", lock->path);

			int fd = mkstemp(temporary);
			if (fd < 0) return (1);
			fcntl(fd, F_SETFD, FD_CLOEXEC);

			int failed = write_all(fd, buffer->data, buffer->size)
					|| fchmod(fd, lock->mode)
					|| fsync(fd);
			if (close(fd)) failed = 1;
			if (!failed && rename(temporary, lock->path)) failed = 1;
			if (failed) unlink(temporary);

			return (failed);
		}

		// Si no se puede crear el temporal, se reescribe en su sitio
		static int rewrite_in_place(t_hist_lock *lock, const t_buffer *buffer) {
			if (lock->regular && (lseek(lock->fd, 0, SEEK_SET) < 0 || ftruncate(lock->fd, 0))) return (1);

			return (write_all(lock->fd, buffer->data, buffer->size) != 0);
		}

		// Reemplaza el contenido del fichero bloqueado por las entradas
		int hist_file_store(t_hist_lock *lock, HIST_ENTRY *const *entries, size_t count) {
			if (!lock || lock->fd < 0) return (1);

			t_buffer buffer = {NULL, 0, 0};
			if (format_entries(entries, count, &buffer)) return (free(buffer.data), 1);

			int failed = 1;
			if (lock->regular) failed = replace_file(lock, &buffer);
			if (failed) failed = rewrite_in_place(lock, &buffer);
			free(buffer.data);

			return (failed);
		}

	#pragma endregion

#pragma endregion
