#pragma region "Includes"

	#include "expansion/pattern.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <dirent.h>
	#include <stdlib.h>
	#include <string.h>
	#include <sys/stat.h>

#pragma endregion

// Expansión de rutas como bash. El patrón llega con barras (field_pattern) y se recorre por
// componentes separados por /: los que no tienen caracteres especiales se añaden tal cual y los
// demás se comparan con las entradas del directorio. Con globstar, ** solo como componente
// entero baja por todos los subdirectorios, sin seguir enlaces. Los resultados se ordenan con
// strcoll y se filtran con GLOBIGNORE

#pragma region "Variables"

	typedef struct s_glob {
		char	**items;
		int		count;
		int		capacity;
		int		flags;			// PATTERN_* de los componentes
		int		hidden;			// * y compañía también coinciden con los ocultos
	} t_glob;

#pragma endregion

#pragma region "Results"

	static void glob_add(t_glob *glob, char *path) {
		if (!path) return;
		if (glob->count + 1 >= glob->capacity) {
			int		capacity = glob->capacity * 2 + 16;
			char	**items = realloc(glob->items, capacity * sizeof(char *));
			if (!items) return (free(path));
			glob->items = items;
			glob->capacity = capacity;
		}
		glob->items[glob->count++] = path;
		glob->items[glob->count] = NULL;
	}

	static char *path_join(const char *base, const char *name, const char *separator) {
		size_t	base_len = strlen(base);
		size_t	name_len = strlen(name);
		size_t	separator_len = strlen(separator);
		char	*path = malloc(base_len + name_len + separator_len + 1);

		if (!path) return (NULL);
		memcpy(path, base, base_len);
		memcpy(path + base_len, name, name_len);
		memcpy(path + base_len + name_len, separator, separator_len + 1);
		return (path);
	}

#pragma endregion

#pragma region "Files"

	static int glob_is_directory(const char *path) {
		struct stat info;
		return (stat(path, &info) == 0 && S_ISDIR(info.st_mode));
	}

	// Un directorio de verdad, no un enlace: ** no sigue enlaces, como en bash
	static int glob_is_real_directory(const char *path) {
		struct stat info;
		return (lstat(path, &info) == 0 && S_ISDIR(info.st_mode));
	}

	static int exists(const char *path) {
		struct stat info;
		return (lstat(path, &info) == 0);
	}

	static DIR *open_base(const char *base) {
		if (!*base) return (opendir("."));
		return (opendir(base));
	}

	static int is_dots(const char *name) {
		return (!strcmp(name, ".") || !strcmp(name, ".."));
	}

	// Un nombre que * puede tocar: los ocultos solo con dotglob, y nunca . ni ..
	static int visible(const t_glob *glob, const char *name) {
		if (is_dots(name)) return (0);
		return (name[0] != '.' || glob->hidden);
	}

#pragma endregion

#pragma region "Walk"

	#pragma region "Component"

		// Lo que ocupa el componente que empieza en pattern, hasta la primera / sin escapar
		static size_t component_len(const char *pattern) {
			size_t i = 0;

			while (pattern[i] && pattern[i] != '/') {
				if (pattern[i] == '\\' && pattern[i + 1]) i++;
				i++;
			}
			return (i);
		}

	#pragma endregion

	#pragma region "Globstar"

		static void glob_walk(t_glob *glob, const char *base, const char *rest);

		// ** al final: todo lo que hay debajo, y con / detrás, solo los directorios
		static void globstar_list(t_glob *glob, const char *base, int directories) {
			DIR *dir = open_base(base);
			if (!dir) return;

			struct dirent *entry;
			while ((entry = readdir(dir))) {
				if (!visible(glob, entry->d_name)) continue;

				char *path = path_join(base, entry->d_name, "");
				if (!path) continue;
				if (!directories)					glob_add(glob, strdup(path));
				else if (glob_is_directory(path))	glob_add(glob, path_join(path, "/", ""));

				if (glob_is_real_directory(path)) {
					char *below = path_join(path, "/", "");
					if (below) globstar_list(glob, below, directories);
					free(below);
				}
				free(path);
			}
			closedir(dir);
		}

		// **/resto: el resto aquí y en cada subdirectorio, a cualquier profundidad
		static void globstar_walk(t_glob *glob, const char *base, const char *rest) {
			glob_walk(glob, base, rest);

			DIR *dir = open_base(base);
			if (!dir) return;

			struct dirent *entry;
			while ((entry = readdir(dir))) {
				if (!visible(glob, entry->d_name)) continue;

				char *path = path_join(base, entry->d_name, "");
				if (path && glob_is_real_directory(path)) {
					char *below = path_join(path, "/", "");
					if (below) globstar_walk(glob, below, rest);
					free(below);
				}
				free(path);
			}
			closedir(dir);
		}

	#pragma endregion

	#pragma region "Literal"

		// Un componente sin caracteres especiales: se añade tal cual. Al final tiene que existir
		static void literal_walk(t_glob *glob, const char *base, const char *component, size_t len, const char *separator, const char *rest) {
			char *name = pattern_unescape(component, len);
			if (!name) return;

			char *path = path_join(base, name, separator);
			free(name);
			if (!path) return;

			if (*rest)											glob_walk(glob, path, rest);
			else if (*separator && glob_is_directory(path))		glob_add(glob, strdup(path));
			else if (!*separator && exists(path))				glob_add(glob, strdup(path));
			free(path);
		}

	#pragma endregion

	#pragma region "Pattern"

		// . y .. solo con un punto escrito y sin globskipdots
		static int entry_allowed(const t_glob *glob, const char *name, const char *component) {
			if (is_dots(name)) return (!shell.options.globskipdots && component[0] == '.' && !glob->hidden);
			return (1);
		}

		// Un componente con caracteres especiales: las entradas del directorio que coinciden
		static void pattern_walk(t_glob *glob, const char *base, const char *component, const char *separator, const char *rest) {
			int flags = glob->flags;
			if (!glob->hidden) flags |= PATTERN_PERIOD;

			t_pattern *pattern = pattern_compile(component, flags);
			if (!pattern) return;

			DIR *dir = open_base(base);
			if (!dir) return (pattern_free(pattern));

			struct dirent *entry;
			while ((entry = readdir(dir))) {
				const char *name = entry->d_name;
				if (!entry_allowed(glob, name, component) || !pattern_test(pattern, name, strlen(name))) continue;

				char *path = path_join(base, name, separator);
				if (!path) continue;
				if (!*separator)					glob_add(glob, strdup(path));
				else if (glob_is_directory(path)) {
					if (*rest)	glob_walk(glob, path, rest);
					else		glob_add(glob, strdup(path));
				}
				free(path);
			}

			closedir(dir);
			pattern_free(pattern);
		}

	#pragma endregion

	#pragma region "Walk"

		// Sigue el patrón desde base, que ya termina en / o está vacío
		static void glob_walk(t_glob *glob, const char *base, const char *rest) {
			size_t len = component_len(rest);
			size_t slashes = 0;
			while (rest[len + slashes] == '/') slashes++;

			char *component = strndup(rest, len);
			char *separator = strndup(rest + len, slashes);
			const char *next = rest + len + slashes;

			if (!component || !separator) {
				free(component);
				free(separator);
				return;
			}

			if (shell.options.globstar && !strcmp(component, "**")) {
				if (*next)	globstar_walk(glob, base, next);
				else {
					if (*base) glob_add(glob, strdup(base));
					globstar_list(glob, base, *separator != '\0');
				}
			}
			else if (!pattern_has_magic(component, (glob->flags & PATTERN_EXTGLOB) != 0))	literal_walk(glob, base, component, len, separator, next);
			else																			pattern_walk(glob, base, component, separator, next);

			free(component);
			free(separator);
		}

	#pragma endregion

#pragma endregion

#pragma region "Ignore"

	// GLOBIGNORE: patrones separados por : que quitan resultados. Si tiene algo, . y .. tampoco
	// salen nunca, como en bash. Es el valor de la última asignación (shell.globignore)
	static int glob_ignored(const char *path) {
		const char *ignore = shell.globignore;
		if (!ignore || !*ignore) return (0);

		size_t end = strlen(path);
		while (end > 1 && path[end - 1] == '/') end--;
		size_t start = end;
		while (start > 0 && path[start - 1] != '/') start--;
		char *name = strndup(path + start, end - start);
		int dots = (name && is_dots(name));
		free(name);
		if (dots) return (1);

		int flags = PATTERN_DEFAULT;
		if (shell.options.extglob) flags |= PATTERN_EXTGLOB;

		for (const char *start = ignore; *start; ) {
			size_t len = 0;
			while (start[len] && start[len] != ':') {
				if (start[len] == '\\' && start[len + 1]) len++;
				len++;
			}

			char *pattern = strndup(start, len);
			int matches = (pattern && *pattern && pattern_match(pattern, path, flags));
			free(pattern);
			if (matches) return (1);

			start += len;
			if (*start == ':') start++;
		}
		return (0);
	}

#pragma endregion

#pragma region "Sort"

	static int compare_paths(const void *left, const void *right) {
		return (strcoll(*(char *const *)left, *(char *const *)right));
	}

#pragma endregion

#pragma region "Paths"

	// Las rutas que coinciden con el patrón, ordenadas, o NULL si no hay ninguna
	char **glob_paths(const char *pattern, int *count) {
		t_glob		glob = {0};
		const char	*ignore = shell.globignore;

		*count = 0;
		glob.hidden = (shell.options.dotglob || (ignore && *ignore));
		if (shell.options.nocaseglob)	glob.flags |= PATTERN_CASEFOLD;
		if (shell.options.extglob)		glob.flags |= PATTERN_EXTGLOB;

		size_t slashes = 0;
		while (pattern[slashes] == '/') slashes++;
		char *base = strndup(pattern, slashes);
		if (!base) return (NULL);
		glob_walk(&glob, base, pattern + slashes);
		free(base);

		int kept = 0;
		for (int i = 0; i < glob.count; ++i) {
			if (glob_ignored(glob.items[i]))	free(glob.items[i]);
			else								glob.items[kept++] = glob.items[i];
		}
		glob.count = kept;

		if (!glob.count) {
			free(glob.items);
			return (NULL);
		}
		glob.items[glob.count] = NULL;
		qsort(glob.items, glob.count, sizeof(char *), compare_paths);
		*count = glob.count;
		return (glob.items);
	}

#pragma endregion
