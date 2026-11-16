#pragma region "Includes"

	#include "executor/executor.h"
	#include "expansion/pattern.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <string.h>
	#include <sys/stat.h>
	#include <unistd.h>

#pragma endregion

#pragma region "File"

	#pragma region "Status"

		typedef enum e_file_status {
			FILE_MISSING,				// no existe
			FILE_DIRECTORY,				// es un directorio
			FILE_NOT_EXECUTABLE,		// existe, pero no se puede ejecutar
			FILE_EXECUTABLE				// existe y se puede ejecutar
		} t_file_status;

		static t_file_status file_status(const char *path) {
			struct stat info;

			if (stat(path, &info))			return (FILE_MISSING);
			if (S_ISDIR(info.st_mode))		return (FILE_DIRECTORY);
			if (access(path, X_OK))			return (FILE_NOT_EXECUTABLE);
			return (FILE_EXECUTABLE);
		}

	#pragma endregion

	#pragma region "Join"

		// Un directorio vacío en el PATH es el actual
		static char *path_join(const char *directory, size_t len, const char *name) {
			if (!len) return (ft_strjoin("./", name, J_FREE_NONE));

			size_t	name_len = strlen(name);
			char	*full = malloc(len + name_len + 2);
			if (!full) return (NULL);

			memcpy(full, directory, len);
			full[len] = '/';
			memcpy(full + len + 1, name, name_len + 1);
			return (full);
		}

	#pragma endregion

#pragma endregion

#pragma region "Ignore"

	// EXECIGNORE, como exec_name_should_ignore de bash: una ruta que casa con alguno de sus
	// patrones (separados por :, con extglob si está activa) no cuenta en la búsqueda
	// del PATH. Una ruta escrita, test -x y la tabla hash no lo miran
	int command_ignored(const char *path) {
		const char *ignore = variable_scalar_get(shell.env, "EXECIGNORE");
		shell.error = 0;
		if (!ignore || !*ignore || !path) return (0);

		for (const char *start = ignore; *start; ) {
			size_t len = 0;
			while (start[len] && start[len] != ':') {
				if (start[len] == '\\' && start[len + 1]) len++;
				len++;
			}

			int flags = PATTERN_DEFAULT;
			if (shell.options.extglob) flags |= PATTERN_EXTGLOB;
			char *pattern = ft_strndup(start, len);
			int matches = (pattern && *pattern && pattern_match(pattern, path, flags));
			free(pattern);
			if (matches) return (1);

			start += len;
			if (*start == ':') start++;
		}
		return (0);
	}

#pragma endregion

#pragma region "Path"

	// Busca name en los directorios de path_value, como bash: el primer ejecutable que no sea un
	// directorio. Si no hay ninguno, el primer fichero que exista, que al ejecutarlo dará
	// Permission denied. Sin PATH, o con PATH vacío, el nombre tal cual, como una ruta relativa
	char *command_path(const char *name, const char *path_value) {
		if (!name) return (NULL);
		if (!path_value || !*path_value) return (ft_strdup(name));

		char		*not_executable = NULL;
		const char	*directory = path_value;

		while (1) {
			const char	*end = strchr(directory, ':');
			size_t		len = (end) ? (size_t)(end - directory) : strlen(directory);
			char		*full = path_join(directory, len, name);

			if (full && command_ignored(full)) {
				free(full);
				full = NULL;
			}
			if (full) {
				t_file_status status = file_status(full);
				if (status == FILE_EXECUTABLE) {
					free(not_executable);
					return (full);
				}
				if (status == FILE_NOT_EXECUTABLE && !not_executable)	not_executable = full;
				else													free(full);
			}

			if (!end) break;
			directory = end + 1;
		}

		return (not_executable);
	}

#pragma endregion

#pragma region "Path All"

	// type -a: todos los ejecutables con ese nombre en el PATH, en orden
	char **command_path_all(const char *name, const char *path_value) {
		if (!name || !path_value || !*path_value) return (NULL);

		size_t		count = 0;
		char		**paths = calloc(1, sizeof(char *));
		const char	*directory = path_value;

		while (paths) {
			const char	*end = strchr(directory, ':');
			size_t		len = (end) ? (size_t)(end - directory) : strlen(directory);
			char		*full = path_join(directory, len, name);

			if (full && !command_ignored(full) && file_status(full) == FILE_EXECUTABLE) {
				char **grown = realloc(paths, (count + 2) * sizeof(char *));
				if (!grown) {
					free(full);
					break;
				}
				paths = grown;
				paths[count++] = full;
				paths[count] = NULL;
			} else free(full);

			if (!end) break;
			directory = end + 1;
		}

		return (paths);
	}

#pragma endregion

#pragma region "Search"

	#pragma region "Hashed"

		// bash usa la ruta guardada sin comprobarla, salvo con checkhash o en modo POSIX: si ya
		// no se puede ejecutar, la olvida y vuelve a buscar
		static char *hashed_path(const char *name) {
			t_hash *hash = hash_find(name, 1);
			if (!hash) return (NULL);

			if ((shell.options.checkhash || shell.options.posix) && file_status(hash->path) != FILE_EXECUTABLE) {
				hash_delete(name);
				return (NULL);
			}

			hash->hits++;
			return (ft_strdup(hash->path));
		}

	#pragma endregion

	#pragma region "Default Path"

		// command -p: el PATH estándar del sistema, el mismo que usa bash
		char *command_standard_path(void) {
			size_t len = confstr(_CS_PATH, NULL, 0);
			if (!len) return (ft_strdup("/bin:/usr/bin"));

			char *value = malloc(len);
			if (!value) return (NULL);
			confstr(_CS_PATH, value, len);
			return (value);
		}

	#pragma endregion

	#pragma region "Search"

		// Ruta del fichero que hay que ejecutar para name, o NULL si no está en el PATH. Un nombre
		// con / se usa tal cual. Lo que se encuentra en el PATH se apunta en la tabla hash, con
		// hashall activo, como hace bash
		char *command_search(const char *name, int flags) {
			if (!name) return (NULL);
			if (strchr(name, '/')) return (ft_strdup(name));

			if (flags & SEARCH_DEFAULT_PATH) {
				char *path_value = command_standard_path();
				char *path = command_path(name, path_value);
				free(path_value);
				return (path);
			}

			char *path = hashed_path(name);
			if (path) return (path);

			const char *path_value = variable_scalar_get(shell.env, "PATH");
			path = command_path(name, path_value);
			if (!path || !path_value || !*path_value) return (path);

			if (shell.options.hashall && file_status(path) == FILE_EXECUTABLE && !hash_add_path(name, path)) {
				t_hash *hash = hash_find(name, 1);
				if (hash) hash->hits = 1;
			}
			return (path);
		}

	#pragma endregion

#pragma endregion
