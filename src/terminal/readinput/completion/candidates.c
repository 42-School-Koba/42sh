#pragma region "Includes"

	#include "terminal/readinput/completion.h"
	#include "internal/shell.h"
	#include "executor/function.h"
	#include "utils/utils.h"

	#include "executor/jobs.h"
	#include "executor/executor.h"
	#include "terminal/terminal.h"
	#include "terminal/readinput/keys.h"

	#include <ctype.h>
	#include <dirent.h>
	#include <fcntl.h>
	#include <poll.h>
	#include <signal.h>
	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>
	#include <sys/stat.h>
	#include <time.h>
	#include <unistd.h>

#pragma endregion

// Las opciones que empiezan por el prefijo, de cada tipo. Al final se ordenan y se quitan
// las repetidas, como un ejecutable que también es builtin.

#pragma region "Matches"

	#pragma region "Add"

		static void matches_add(t_matches *matches, const char *name, int directory) {
			if (matches->count == matches->capacity) {
				size_t capacity = matches->capacity * 2;
				if (!capacity) capacity = 64;
				t_match *grown = realloc(matches->items, capacity * sizeof(t_match));
				if (!grown) return;
				matches->items = grown;
				matches->capacity = capacity;
			}

			char *copy = ft_strdup(name);
			if (!copy) return;
			matches->items[matches->count].name = copy;
			matches->items[matches->count].directory = directory;
			matches->count++;
		}

		// Añade name si empieza por prefix
		static void add_if_prefix(t_matches *matches, const char *name, const char *prefix, int directory) {
			if (name && !strncmp(name, prefix, strlen(prefix))) matches_add(matches, name, directory);
		}

	#pragma endregion

	#pragma region "Finish"

		static int compare_matches(const void *left, const void *right) {
			return (strcmp(((const t_match *)left)->name, ((const t_match *)right)->name));
		}

		// Ordena y quita las repetidas. Si un nombre es directorio en alguna fuente, se queda así
		static void matches_finish(t_matches *matches) {
			size_t kept = 0;

			if (!matches->count) return;
			qsort(matches->items, matches->count, sizeof(t_match), compare_matches);
			for (size_t i = 0; i < matches->count; ++i) {
				if (kept && !strcmp(matches->items[kept - 1].name, matches->items[i].name)) {
					matches->items[kept - 1].directory |= matches->items[i].directory;
					free(matches->items[i].name);
					continue;
				}
				matches->items[kept++] = matches->items[i];
			}
			matches->count = kept;
		}

	#pragma endregion

	#pragma region "Free"

		void matches_free(t_matches *matches) {
			for (size_t i = 0; i < matches->count; ++i) free(matches->items[i].name);
			free(matches->items);
			memset(matches, 0, sizeof(*matches));
		}

	#pragma endregion

#pragma endregion

#pragma region "Interrupt"

	// Desde el editor, un recorrido largo (el PATH entero, un directorio lento) se abandona
	// si llega una tecla: la completación no hace nada y la tecla se atiende al momento. Solo
	// pasado INTERRUPT_AFTER: una completación rápida con teclas ya escritas detrás (Tab y /
	// seguidos) se hace entera, como en readline
	#define INTERRUPT_EVERY		32
	#define INTERRUPT_AFTER		250			// milisegundos

	static int				g_interruptible;
	static int				g_interrupted;
	static struct timespec	g_scan_start;

	// Ha pasado INTERRUPT_AFTER y hay una tecla esperando, en la cola del editor o en el terminal
	static int interrupt_check(void) {
		struct timespec now;

		clock_gettime(CLOCK_MONOTONIC, &now);
		long elapsed = (now.tv_sec - g_scan_start.tv_sec) * 1000 + (now.tv_nsec - g_scan_start.tv_nsec) / 1000000;
		if (elapsed < INTERRUPT_AFTER) return (0);

		struct pollfd input = { .fd = STDIN_FILENO, .events = POLLIN, .revents = 0 };
		if (key_pending() || poll(&input, 1, 0) > 0) g_interrupted = 1;
		return (g_interrupted);
	}

	// Cada INTERRUPT_EVERY llamadas, para no hacer una llamada al sistema por fichero
	static int scan_interrupted(void) {
		static unsigned int calls;

		if (!g_interruptible) return (0);
		if (g_interrupted) return (1);
		if (++calls % INTERRUPT_EVERY) return (0);
		return (interrupt_check());
	}

	// Antes de cada directorio
	static int scan_interrupted_now(void) {
		if (!g_interruptible) return (0);
		if (g_interrupted) return (1);
		return (interrupt_check());
	}

#pragma endregion

#pragma region "Permissions"

	// El usuario y los grupos efectivos, para decidir con los permisos del stat si un fichero
	// es ejecutable sin otra llamada por fichero. Si hay más grupos de los que caben, access
	#define CREDENTIAL_GROUPS	64

	static struct {
		uid_t	user;
		gid_t	groups[CREDENTIAL_GROUPS + 1];
		int		count;				// -1: demasiados grupos
	} g_credentials;

	static void credentials_load(void) {
		g_credentials.user = geteuid();
		g_credentials.groups[0] = getegid();
		int count = getgroups(CREDENTIAL_GROUPS, g_credentials.groups + 1);
		if (count < 0)	g_credentials.count = -1;
		else			g_credentials.count = count + 1;
	}

	static int credentials_group(gid_t group) {
		for (int i = 0; i < g_credentials.count; ++i)
			if (g_credentials.groups[i] == group) return (1);
		return (0);
	}

	// Como access(X_OK) con el usuario efectivo: root, cualquier x; el dueño, la suya; un
	// grupo del usuario, la del grupo; los demás, la de otros
	static int stat_executable(const char *full, const struct stat *info) {
		if (S_ISDIR(info->st_mode)) return (0);
		if (!(info->st_mode & (S_IXUSR | S_IXGRP | S_IXOTH))) return (0);
		if (g_credentials.count < 0) return (!access(full, X_OK));
		if (!g_credentials.user) return (1);
		if (info->st_uid == g_credentials.user) return ((info->st_mode & S_IXUSR) != 0);
		if (credentials_group(info->st_gid)) return ((info->st_mode & S_IXGRP) != 0);
		return ((info->st_mode & S_IXOTH) != 0);
	}

#pragma endregion

#pragma region "Files"

	#pragma region "Join"

		static char *path_join(const char *directory, const char *name) {
			if (!directory || !*directory) return (ft_strdup(name));
			return (ft_strjoin_sep(directory, "/", name, J_FREE_NONE));
		}

	#pragma endregion

	#pragma region "Files"

		typedef enum e_file_filter {
			FILES_ALL,
			FILES_EXECUTABLE,			// ejecutables y directorios
			FILES_DIRECTORY,
			FILES_COMMAND				// solo ejecutables, sin directorios: los del PATH
		} t_file_filter;

		// Los ejecutables del PATH que EXECIGNORE quita, como en la búsqueda
		static int command_ignored_in(const char *directory, const char *name) {
			char *full = path_join(directory, name);
			int ignored = command_ignored(full);
			free(full);
			return (ignored);
		}

		// Las entradas del directorio que empiezan por prefix, también las ocultas, salvo . y ..
		// con el prefijo vacío, como readline con match-hidden-files
		static void add_files(t_matches *matches, const char *directory, const char *prefix, t_file_filter filter) {
			const char	*path = directory;
			size_t		prefix_len = strlen(prefix);

			if (!path || !*path) path = ".";
			DIR *dir = opendir(path);
			if (!dir) return;

			credentials_load();
			struct dirent *entry;
			while ((entry = readdir(dir))) {
				const char *name = entry->d_name;

				if (scan_interrupted()) break;

				if (strncmp(name, prefix, prefix_len)) continue;
				if (!prefix_len && (!strcmp(name, ".") || !strcmp(name, ".."))) continue;

				char		*full = path_join(directory, name);
				struct stat	info;
				int			is_directory = 0;
				int			exists = (full && !stat(full, &info));

				if (exists) is_directory = S_ISDIR(info.st_mode);
				int executable = (exists && stat_executable(full, &info));
				free(full);

				if (filter == FILES_DIRECTORY && !is_directory) continue;
				if (filter == FILES_EXECUTABLE && !is_directory && !executable) continue;
				if (filter == FILES_COMMAND && !executable) continue;
				if (filter == FILES_COMMAND && command_ignored_in(directory, name)) continue;
				matches_add(matches, name, is_directory);
			}
			closedir(dir);
		}

	#pragma endregion

#pragma endregion

#pragma region "Commands"

	#pragma region "Reserved"

		static void add_reserved(t_matches *matches, const char *prefix) {
			static const char *reserved[] = {
				"!", "[[", "]]", "{", "}", "case", "coproc", "do", "done", "elif", "else", "esac",
				"fi", "for", "function", "if", "in", "select", "then", "time", "until", "while", NULL
			};

			for (size_t i = 0; reserved[i]; ++i) add_if_prefix(matches, reserved[i], prefix, 0);
		}

	#pragma endregion

	#pragma region "Tables"

		static void add_aliases(t_matches *matches, const char *prefix) {
			for (unsigned int i = 0; i < shell.alias_buckets; ++i)
				for (t_alias *alias = shell.alias[i]; alias; alias = alias->next) add_if_prefix(matches, alias->name, prefix, 0);
		}

		static void add_builtins(t_matches *matches, const char *prefix) {
			char **names = builtin_to_array(0, 0, 0);

			for (size_t i = 0; names && names[i]; ++i) add_if_prefix(matches, names[i], prefix, 0);
			array_free(names);
		}

		static void add_functions(t_matches *matches, const char *prefix) {
			for (int i = 0; i < HASH_SIZE; ++i)
				for (t_function *function = shell.function[i]; function; function = function->next) add_if_prefix(matches, function->name, prefix, 0);
		}

		static void add_hashed(t_matches *matches, const char *prefix) {
			for (unsigned int i = 0; i < shell.hash_buckets; ++i)
				for (t_hash *entry = shell.hash[i]; entry; entry = entry->next) add_if_prefix(matches, entry->name, prefix, 0);
		}

	#pragma endregion

	#pragma region "Path Cache"

		// Los nombres de cada directorio del PATH, por dispositivo e inodo, mientras no cambie
		// la fecha de modificación del directorio. Si un fichero es ejecutable se averigua solo
		// cuando hace falta y se guarda: con un prefijo, se vuelve a comprobar (son pocas
		// opciones); sin prefijo, se fía de lo guardado salvo para lo que no era ejecutable.
		// Así Tab con la línea vacía no hace un stat por fichero de todo el PATH cada vez, que
		// con un PATH lento (las carpetas de Windows en WSL) tarda segundos
		#define CACHE_SETTLE	2			// segundos que tiene que llevar sin cambios un directorio

		typedef enum e_entry_state {
			ENTRY_UNKNOWN,
			ENTRY_EXECUTABLE,
			ENTRY_OTHER						// no ejecutable, directorio o roto
		} t_entry_state;

		typedef struct s_command_entry {
			char			*name;
			t_entry_state	state;
		} t_command_entry;

		typedef struct s_command_cache {
			dev_t					device;
			ino_t					inode;
			struct timespec			modified;
			int						settled;		// no ha cambiado justo antes de leerlo
			unsigned int			generation;		// el último recorrido del PATH que lo usó
			t_command_entry			*entries;
			size_t					count;
			struct s_command_cache	*next;
		} t_command_cache;

		static t_command_cache	*g_command_cache;
		static unsigned int		g_command_generation;

		static void cache_entry_free(t_command_cache *cache) {
			for (size_t i = 0; i < cache->count; ++i) free(cache->entries[i].name);
			free(cache->entries);
			free(cache);
		}

		void command_cache_clear(void) {
			while (g_command_cache) {
				t_command_cache *next = g_command_cache->next;
				cache_entry_free(g_command_cache);
				g_command_cache = next;
			}
		}

		// Quita los directorios que el último recorrido completo del PATH no ha usado
		static void cache_prune(void) {
			t_command_cache **link = &g_command_cache;

			while (*link) {
				t_command_cache *cache = *link;
				if (cache->generation == g_command_generation) {
					link = &cache->next;
					continue;
				}
				*link = cache->next;
				cache_entry_free(cache);
			}
		}

		// Si el fichero es ejecutable, y lo apunta en la entrada
		static int cache_check(const char *directory, t_command_entry *entry) {
			char		*full = path_join(directory, entry->name);
			struct stat	info;

			entry->state = ENTRY_OTHER;
			if (!stat(full, &info) && stat_executable(full, &info)) entry->state = ENTRY_EXECUTABLE;
			free(full);
			return (entry->state == ENTRY_EXECUTABLE);
		}

		// Los nombres del directorio, sin . ni .. ni lo que readdir ya sabe que es un directorio.
		// Los que empiezan por el prefijo se comprueban ya, con el directorio abierto: en algunos
		// sistemas de ficheros (las carpetas de Windows en WSL) readdir trae los datos de cada
		// fichero y un stat justo después es mucho más barato que luego. NULL si no se puede
		// abrir o si llega una tecla
		static t_command_cache *cache_read(const char *directory, const char *path, const struct stat *info, const char *prefix) {
			size_t prefix_len = strlen(prefix);
			DIR *dir = opendir(path);
			if (!dir) return (NULL);

			t_command_cache	*cache = calloc(1, sizeof(t_command_cache));
			size_t			capacity = 0;
			struct dirent	*entry;

			cache->device = info->st_dev;
			cache->inode = info->st_ino;
			cache->modified = info->st_mtim;
			cache->settled = (time(NULL) - info->st_mtim.tv_sec >= CACHE_SETTLE);
			while ((entry = readdir(dir))) {
				if (scan_interrupted()) {
					closedir(dir);
					cache_entry_free(cache);
					return (NULL);
				}
				if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..") || entry->d_type == DT_DIR) continue;
				if (cache->count == capacity) {
					capacity = (capacity) ? capacity * 2 : 64;
					cache->entries = realloc(cache->entries, capacity * sizeof(t_command_entry));
				}
				cache->entries[cache->count].name = ft_strdup(entry->d_name);
				cache->entries[cache->count].state = ENTRY_UNKNOWN;
				if (!strncmp(entry->d_name, prefix, prefix_len)) cache_check(directory, &cache->entries[cache->count]);
				cache->count++;
			}
			closedir(dir);
			return (cache);
		}

		// El directorio en la caché, leído de nuevo si ha cambiado o si se guardó recién cambiado
		static t_command_cache *cache_get(const char *directory, const char *prefix, int *fresh_read) {
			const char	*path = (*directory) ? directory : ".";
			struct stat	info;

			*fresh_read = 0;
			if (stat(path, &info) || !S_ISDIR(info.st_mode)) return (NULL);

			t_command_cache **link = &g_command_cache;
			while (*link && ((*link)->device != info.st_dev || (*link)->inode != info.st_ino)) link = &(*link)->next;

			t_command_cache *cache = *link;
			if (cache && cache->settled && cache->modified.tv_sec == info.st_mtim.tv_sec && cache->modified.tv_nsec == info.st_mtim.tv_nsec) return (cache);

			t_command_cache *fresh = cache_read(directory, path, &info, prefix);
			if (!fresh) return (NULL);
			*fresh_read = 1;
			if (cache) {
				fresh->next = cache->next;
				cache_entry_free(cache);
			}
			else fresh->next = NULL;
			*link = fresh;
			return (fresh);
		}

	#pragma endregion

	#pragma region "Path"

		// Los ejecutables de un directorio del PATH. Un directorio vacío es el actual
		static void add_path_directory(t_matches *matches, const char *directory, const char *prefix) {
			size_t			prefix_len = strlen(prefix);
			int				fresh_read;
			t_command_cache	*cache = cache_get(directory, prefix, &fresh_read);

			if (!cache) return;
			cache->generation = g_command_generation;
			for (size_t i = 0; i < cache->count; ++i) {
				t_command_entry *entry = &cache->entries[i];

				if (strncmp(entry->name, prefix, prefix_len)) continue;
				// Recién leído, ya está comprobado
				if (fresh_read && entry->state != ENTRY_UNKNOWN) {
					if (entry->state != ENTRY_EXECUTABLE) continue;
				}
				else if (entry->state != ENTRY_EXECUTABLE || prefix_len) {
					if (scan_interrupted()) return;
					if (!cache_check(directory, entry)) continue;
				}
				if (command_ignored_in(directory, entry->name)) continue;
				matches_add(matches, entry->name, 0);
			}
		}

		// Los ejecutables de cada directorio del PATH
		static void add_path(t_matches *matches, const char *prefix) {
			const char *path = variable_scalar_get(shell.env, "PATH");
			if (!path) return;

			credentials_load();
			++g_command_generation;
			const char *start = path;
			while (1) {
				const char	*end = strchr(start, ':');
				size_t		len = strlen(start);

				if (scan_interrupted_now()) return;
				if (end) len = (size_t)(end - start);
				char *directory = ft_strndup(start, len);
				add_path_directory(matches, directory, prefix);
				free(directory);

				if (!end) break;
				start = end + 1;
			}
			if (!g_interrupted) cache_prune();
		}

	#pragma endregion

	#pragma region "Commands"

		// Como bash, en posición de comando también salen los directorios del actual
		static void add_commands(t_matches *matches, const char *prefix) {
			add_aliases(matches, prefix);
			add_reserved(matches, prefix);
			add_functions(matches, prefix);
			add_builtins(matches, prefix);
			add_hashed(matches, prefix);
			add_path(matches, prefix);
			// Los directorios del actual, solo si no hay ninguna orden, como bash
			if (!matches->count) add_files(matches, NULL, prefix, FILES_DIRECTORY);
		}

	#pragma endregion

#pragma endregion

#pragma region "Names"

	#pragma region "Variables"

		// Las variables de todos los entornos, del actual hacia fuera
		static void add_variables(t_matches *matches, const char *prefix) {
			for (t_env *env = shell.env; env; env = env->parent)
				for (int i = 0; i < HASH_SIZE; ++i)
					for (t_var *var = env->variable[i]; var; var = var->next) add_if_prefix(matches, var->key, prefix, 0);
		}

	#pragma endregion

	#pragma region "Users"

		// El primer campo de cada línea de un fichero del sistema. Se lee el fichero y no se usa
		// getpwent: NSS carga módulos con dlopen que se quedan en memoria hasta el final
		static void add_file_names(t_matches *matches, const char *path, const char *separators, const char *prefix) {
			FILE *file = fopen(path, "re");
			if (!file) return;

			char line[4096];
			while (fgets(line, sizeof(line), file)) {
				if (line[0] == '#' || line[0] == '+' || line[0] == '-') continue;
				line[strcspn(line, separators)] = '\0';
				if (line[0] && line[0] != '\n') add_if_prefix(matches, line, prefix, 0);
			}
			fclose(file);
		}

		static void add_users(t_matches *matches, const char *prefix) {
			add_file_names(matches, "/etc/passwd", ":\n", prefix);
		}

	#pragma endregion

	#pragma region "Options"

		// Nombres de las opciones de set -o o de shopt
		static void add_options(t_matches *matches, const char *prefix, int type) {
			int			option_type;
			const char	*name;

			for (size_t i = 0; (name = option_name(i, &option_type)); ++i)
				if (option_type == type) add_if_prefix(matches, name, prefix, 0);
		}

	#pragma endregion

	#pragma region "Builtin Options"

		// La línea de sintaxis del builtin, como "cd [-L | [-P [-e]]] [dir]". La ayuda la escribe
		// en la salida estándar, así que se lee de una tubería
		static char *builtin_syntax(const t_builtin *builtin) {
			int		pipe_fds[2];
			char	text[4096];
			ssize_t	readed;

			if (!builtin->help || pipe(pipe_fds)) return (NULL);
			int saved_stdout = dup(STDOUT_FILENO);
			if (saved_stdout < 0) {
				close(pipe_fds[0]);
				close(pipe_fds[1]);
				return (NULL);
			}

			dup2(pipe_fds[1], STDOUT_FILENO);
			close(pipe_fds[1]);
			builtin->help(HELP_SYNTAX, 0);
			dup2(saved_stdout, STDOUT_FILENO);
			close(saved_stdout);

			fcntl(pipe_fds[0], F_SETFL, O_NONBLOCK);
			readed = read(pipe_fds[0], text, sizeof(text) - 1);
			close(pipe_fds[0]);
			if (readed <= 0) return (NULL);
			text[readed] = '\0';
			return (ft_strdup(text));
		}

		// Las opciones de una letra de la sintaxis: un - detrás de [, | o un blanco
		static void add_builtin_options(t_matches *matches, const char *command, const char *prefix) {
			t_builtin *builtin = builtin_find(command);
			if (!builtin) return;

			char *syntax = builtin_syntax(builtin);
			if (!syntax) return;

			// La sintaxis empieza por "nombre: "
			char *text = strchr(syntax, ':');
			if (!text) text = syntax;
			for (size_t i = 1; text[i] && text[i + 1]; ++i) {
				char option[3] = { '-', text[i + 1], '\0' };

				if (text[i] != '-' || !strchr("[| ", text[i - 1])) continue;
				if (!(isalnum((unsigned char)text[i + 1]) || text[i + 1] == '@')) continue;
				if (text[i + 2] && !strchr("] |.", text[i + 2])) continue;
				add_if_prefix(matches, option, prefix, 0);
			}
			free(syntax);
		}

	#pragma endregion

#pragma endregion

#pragma region "Actions"

	// Las acciones de compgen y complete, como gen_action_completions de bash: cada una en el
	// orden en que bash la genera, sin ordenar el conjunto ni quitar repetidas

	#pragma region "Sorted"

		static int compare_names(const void *left, const void *right) {
			return (strcmp(*(char *const *)left, *(char *const *)right));
		}

		// Añade los nombres de un array ordenados, sin repetir, y lo libera
		static void add_sorted(t_matches *matches, char **names, size_t count, const char *prefix) {
			if (!names) return;

			qsort(names, count, sizeof(char *), compare_names);
			for (size_t i = 0; i < count; ++i) {
				if (!i || strcmp(names[i], names[i - 1])) add_if_prefix(matches, names[i], prefix, 0);
			}
			free(names);
		}

	#pragma endregion

	#pragma region "Variables"

		// Las variables visibles, ordenadas: la de un ámbito interior tapa a la de fuera
		static void add_visible_variables(t_matches *matches, const char *prefix, unsigned int need) {
			size_t	count = 0, capacity = 64;
			char	**names = malloc(capacity * sizeof(char *));
			if (!names) return;

			for (t_env *env = shell.env; env; env = env->parent) {
				for (int i = 0; i < HASH_SIZE; ++i) {
					for (t_var *var = env->variable[i]; var; var = var->next) {
						t_var *visible = variable_get(shell.env, var->key, 0);
						shell.error = 0;
						if (visible != var) continue;
						if (need && !(var->flags & need)) continue;
						// Las declaradas sin valor no se ven, como en bash
						if (!(var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) && !var->data.scalar) continue;
						if (count == capacity) {
							char **grown = realloc(names, (capacity *= 2) * sizeof(char *));
							if (!grown) { free(names); return; }
							names = grown;
						}
						names[count++] = var->key;
					}
				}
			}
			add_sorted(matches, names, count, prefix);
		}

	#pragma endregion

	#pragma region "Tables"

		static void add_aliases_sorted(t_matches *matches, const char *prefix) {
			size_t	count = 0;
			for (unsigned int i = 0; i < shell.alias_buckets; ++i)
				for (t_alias *alias = shell.alias[i]; alias; alias = alias->next) count++;

			char **names = (count) ? malloc(count * sizeof(char *)) : NULL;
			if (!names) return;
			count = 0;
			for (unsigned int i = 0; i < shell.alias_buckets; ++i)
				for (t_alias *alias = shell.alias[i]; alias; alias = alias->next) names[count++] = alias->name;
			add_sorted(matches, names, count, prefix);
		}

		static void add_functions_sorted(t_matches *matches, const char *prefix) {
			size_t	count = 0;
			for (int i = 0; i < HASH_SIZE; ++i)
				for (t_function *function = shell.function[i]; function; function = function->next) count++;

			char **names = (count) ? malloc(count * sizeof(char *)) : NULL;
			if (!names) return;
			count = 0;
			for (int i = 0; i < HASH_SIZE; ++i)
				for (t_function *function = shell.function[i]; function; function = function->next) names[count++] = function->name;
			add_sorted(matches, names, count, prefix);
		}

		// disabled: 0 los activos, 1 los desactivados (enable -n) y 2 todos
		static void add_builtins_sorted(t_matches *matches, const char *prefix, int disabled) {
			char	**names = builtin_to_array(disabled, 0, 0);
			size_t	count = 0;

			while (names && names[count]) count++;
			if (!names) return;
			qsort(names, count, sizeof(char *), compare_names);
			for (size_t i = 0; i < count; ++i) add_if_prefix(matches, names[i], prefix, 0);
			array_free(names);
		}

		// Las palabras reservadas en el orden de bash
		static void add_keywords(t_matches *matches, const char *prefix) {
			static const char *keywords[] = {
				"if", "then", "else", "elif", "fi", "case", "esac", "for", "select", "while", "until",
				"do", "done", "in", "function", "time", "{", "}", "!", "[[", "]]", "coproc", NULL
			};

			for (size_t i = 0; keywords[i]; ++i) add_if_prefix(matches, keywords[i], prefix, 0);
		}

	#pragma endregion

	#pragma region "Jobs"

		// El nombre de un trabajo es la primera palabra de su orden, como en bash
		static void add_jobs(t_matches *matches, const char *prefix, t_comp_action action) {
			for (t_job *job = jobs_list(); job; job = job->next) {
				if (job->internal || !job->processes || !job->processes->text) continue;
				if (action == CA_RUNNING && !job_is_running(job)) continue;
				if (action == CA_STOPPED && !job_is_stopped(job)) continue;

				const char	*text = job->processes->text;
				char		*name = ft_strndup(text, strcspn(text, " \t"));
				if (name) add_if_prefix(matches, name, prefix, 0);
				free(name);
			}
		}

	#pragma endregion

	#pragma region "Signals"

		// EXIT, las señales por número y las trampas propias del shell, como bash
		static void add_signals(t_matches *matches, const char *prefix) {
			add_if_prefix(matches, "EXIT", prefix, 0);
			for (int sig = 1; sig < NSIG; ++sig) add_if_prefix(matches, signal_to_str(sig), prefix, 0);
			add_if_prefix(matches, "DEBUG", prefix, 0);
			add_if_prefix(matches, "ERR", prefix, 0);
			add_if_prefix(matches, "RETURN", prefix, 0);
		}

	#pragma endregion

	#pragma region "System"

		static void add_groups(t_matches *matches, const char *prefix) {
			add_file_names(matches, "/etc/group", ":\n", prefix);
		}

		static void add_services(t_matches *matches, const char *prefix) {
			add_file_names(matches, "/etc/services", " \t\n", prefix);
		}

		#define HOSTFILE_DEPTH	32

		static int host_space(char c) {
			return (c == ' ' || c == '\t' || c == '\r' || c == '\n');
		}

		// Como snarf_hosts_from_file de bash: en cada línea, la dirección (si empieza por un
		// dígito) y detrás los nombres, hasta un # al principio de una palabra. $include lee
		// otro fichero, salvo uno que ya se está leyendo (bash se cae)
		static void read_hostfile(t_matches *matches, const char *path, const char *prefix, dev_t *devices, ino_t *inodes, int depth) {
			FILE *file = fopen(path, "re");
			if (!file) return;

			struct stat info;
			if (fstat(fileno(file), &info) || depth >= HOSTFILE_DEPTH) return ((void)fclose(file));
			for (int i = 0; i < depth; ++i)
				if (devices[i] == info.st_dev && inodes[i] == info.st_ino) return ((void)fclose(file));
			devices[depth] = info.st_dev;
			inodes[depth] = info.st_ino;

			char	*line = NULL;
			size_t	size = 0;
			while (getline(&line, &size, file) != -1) {
				size_t i = 0;
				while (host_space(line[i])) i++;
				if (!line[i] || line[i] == '#') continue;

				if (!strncmp(line + i, "$include ", 9)) {
					char *name = line + i + 9;
					while (*name == ' ' || *name == '\t') name++;
					size_t len = 0;
					while (name[len] && !host_space(name[len])) len++;
					name[len] = '\0';
					read_hostfile(matches, name, prefix, devices, inodes, depth + 1);
					continue;
				}

				if (isdigit((unsigned char)line[i]))
					while (line[i] && !host_space(line[i])) i++;
				while (line[i]) {
					while (host_space(line[i])) i++;
					if (!line[i] || line[i] == '#') break;
					size_t start = i;
					while (line[i] && !host_space(line[i])) i++;
					char saved = line[i];
					line[i] = '\0';
					add_if_prefix(matches, line + start, prefix, 0);
					line[i] = saved;
				}
			}
			free(line);
			fclose(file);
		}

		// Los nombres de HOSTFILE o, si no tiene valor o no se puede leer, de /etc/hosts, como
		// dice el manual de bash (que con uno así no da ninguno)
		static void add_hostnames(t_matches *matches, const char *prefix) {
			const char *path = variable_scalar_get(shell.env, "HOSTFILE");
			shell.error = 0;
			if (!path || !*path || access(path, R_OK)) path = "/etc/hosts";

			dev_t devices[HOSTFILE_DEPTH];
			ino_t inodes[HOSTFILE_DEPTH];
			read_hostfile(matches, path, prefix, devices, inodes, 0);
		}

		// hostcomplete: los nombres con la @ que los precede, como hostname_completion_function
		static void add_hostnames_at(t_matches *matches, const char *prefix) {
			t_matches hosts = {0};

			add_hostnames(&hosts, prefix + (*prefix == '@'));
			for (size_t i = 0; i < hosts.count; ++i) {
				char *name = ft_strjoin("@", hosts.items[i].name, J_FREE_NONE);
				if (name) matches_add(matches, name, 0);
				free(name);
			}
			matches_free(&hosts);
		}

	#pragma endregion

	#pragma region "Commands"

		// Como command_word_completion_function: alias, palabras reservadas, funciones, builtins
		// y los ejecutables del PATH. Con una / en la palabra, ficheros
		static void add_command_words(t_matches *matches, const char *word) {
			if (strchr(word, '/')) {
				matches_paths(matches, word, 0);
				return;
			}
			add_aliases_sorted(matches, word);
			add_keywords(matches, word);
			add_functions_sorted(matches, word);
			add_builtins_sorted(matches, word, 0);
			add_path(matches, word);
		}

	#pragma endregion

	#pragma region "Paths"

		// Ficheros o directorios de la palabra, como rl_filename_completion_function: el
		// directorio de la palabra se conserva tal cual (también ~) y se busca el resto. Como
		// con match-hidden-files, salen los ocultos, salvo . y .. con el nombre vacío
		void matches_paths(t_matches *matches, const char *word, int directories) {
			const char	*slash = strrchr(word, '/');
			const char	*base = (slash) ? slash + 1 : word;
			char		*shown = ft_strndup(word, base - word);
			char		*directory = ft_strdup(shown);

			if (directory && directory[0] == '~') {
				size_t	user_len = strcspn(directory + 1, "/");
				char	*user = ft_strndup(directory + 1, user_len);
				char	*home = (user && *user) ? get_home_by_name(user) : get_home();
				if (home) {
					char *joined = ft_strjoin(home, directory + 1 + user_len, J_FREE_VAL_1);
					free(directory);
					directory = joined;
				}
				free(user);
			}
			if (!shown || !directory) {
				free(shown);
				free(directory);
				return;
			}

			DIR *dir = opendir((*directory) ? directory : ".");
			struct dirent *entry;
			while (dir && (entry = readdir(dir))) {
				const char *name = entry->d_name;

				if (strncmp(name, base, strlen(base))) continue;
				if (!*base && (!strcmp(name, ".") || !strcmp(name, ".."))) continue;

				char		*full = ft_strjoin(directory, name, J_FREE_NONE);
				struct stat	info;
				int			is_directory = (full && !stat(full, &info) && S_ISDIR(info.st_mode));
				free(full);
				if (directories && !is_directory) continue;

				char *path = ft_strjoin(shown, name, J_FREE_NONE);
				if (path) matches_add(matches, path, is_directory);
				free(path);
			}
			if (dir) closedir(dir);
			free(shown);
			free(directory);
		}

	#pragma endregion

	#pragma region "Action"

		void matches_append(t_matches *matches, const char *name, int directory) {
			matches_add(matches, name, directory);
		}

		void matches_sort(t_matches *matches) {
			matches_finish(matches);
		}

		void matches_action(t_matches *matches, t_comp_action action, const char *word) {
			switch (action) {
				case CA_ALIAS:		add_aliases_sorted(matches, word);						break;
				case CA_ARRAYVAR:	add_visible_variables(matches, word, VAR_ARRAY);		break;
				case CA_BINDING:																break;
				case CA_BUILTIN:	add_builtins_sorted(matches, word, 2);					break;
				case CA_DISABLED:	add_builtins_sorted(matches, word, 1);					break;
				case CA_ENABLED:	add_builtins_sorted(matches, word, 0);					break;
				case CA_EXPORT:		add_visible_variables(matches, word, VAR_EXPORTED);	break;
				case CA_FUNCTION:	add_functions_sorted(matches, word);					break;
				case CA_HELPTOPIC:	add_builtins_sorted(matches, word, 2);					break;
				case CA_HOSTNAME:	add_hostnames(matches, word);							break;
				case CA_JOB:
				case CA_RUNNING:
				case CA_STOPPED:	add_jobs(matches, word, action);						break;
				case CA_KEYWORD:	add_keywords(matches, word);							break;
				case CA_SETOPT:		add_options(matches, word, O_SET);						break;
				case CA_SHOPT:		add_options(matches, word, O_SHOPT);					break;
				case CA_SIGNAL:		add_signals(matches, word);								break;
				case CA_VARIABLE:	add_visible_variables(matches, word, 0);				break;
				case CA_COMMAND:	add_command_words(matches, word);						break;
				case CA_FILE:		matches_paths(matches, word, 0);						break;
				case CA_USER:		add_users(matches, word);								break;
				case CA_GROUP:		add_groups(matches, word);								break;
				case CA_SERVICE:	add_services(matches, word);							break;
				case CA_DIRECTORY:	matches_paths(matches, word, 1);						break;
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "FIGNORE"

	// Un nombre más largo que alguno de los sufijos de FIGNORE que acaba en él, como
	// name_is_acceptable de bash
	static int name_ignored(const char *name, const char *suffixes) {
		size_t len = strlen(name);

		while (*suffixes) {
			size_t suffix_len = strcspn(suffixes, ":");
			if (suffix_len && len > suffix_len && !strncmp(name + len - suffix_len, suffixes, suffix_len)) return (1);
			suffixes += suffix_len;
			if (*suffixes == ':') suffixes++;
		}
		return (0);
	}

	// Quita los nombres que FIGNORE ignora, como _ignore_completion_names de bash. Si no queda
	// ninguno, sin force_fignore se quedan todos
	void matches_fignore(t_matches *matches) {
		const char *suffixes = variable_scalar_get(shell.env, "FIGNORE");
		shell.error = 0;
		if (!suffixes || !*suffixes || !matches->count) return;

		size_t kept = 0;
		for (size_t i = 0; i < matches->count; ++i)
			if (!name_ignored(matches->items[i].name, suffixes)) kept++;
		if (!kept && !shell.options.force_fignore) return;

		kept = 0;
		for (size_t i = 0; i < matches->count; ++i) {
			if (name_ignored(matches->items[i].name, suffixes)) free(matches->items[i].name);
			else matches->items[kept++] = matches->items[i];
		}
		matches->count = kept;
	}

#pragma endregion

#pragma region "Collect"

	// Todas las opciones del contexto, ordenadas y sin repetir
	void matches_collect(const t_completion *completion, t_matches *matches) {
		const char *prefix = completion->prefix;

		memset(matches, 0, sizeof(*matches));
		if (!prefix) return;

		switch (completion->kind) {
			case COMPLETE_COMMAND:			add_commands(matches, prefix);										break;
			case COMPLETE_FILE:				add_files(matches, completion->directory, prefix, FILES_ALL);		break;
			case COMPLETE_EXECUTABLE:		add_files(matches, completion->directory, prefix, FILES_EXECUTABLE);	break;
			case COMPLETE_DIRECTORY:		add_files(matches, completion->directory, prefix, FILES_DIRECTORY);	break;
			case COMPLETE_VARIABLE:
			case COMPLETE_BRACE:
			case COMPLETE_VARIABLE_NAME:	add_variables(matches, prefix);										break;
			case COMPLETE_USER:				add_users(matches, prefix);											break;
			case COMPLETE_HOSTNAME:			add_hostnames_at(matches, prefix);									break;
			case COMPLETE_ALIAS:			add_aliases(matches, prefix);										break;
			case COMPLETE_BUILTIN:			add_builtins(matches, prefix);										break;
			case COMPLETE_SET_OPTION:		add_options(matches, prefix, O_SET);								break;
			case COMPLETE_SHOPT_OPTION:		add_options(matches, prefix, O_SHOPT);								break;
			case COMPLETE_BUILTIN_OPTION:	add_builtin_options(matches, completion->command, prefix);		break;
		}
		matches_finish(matches);
	}

	// Lo mismo desde el editor: si llega una tecla mientras se buscan, devuelve 0 sin opciones
	int matches_collect_interruptible(const t_completion *completion, t_matches *matches) {
		g_interruptible = 1;
		g_interrupted = 0;
		clock_gettime(CLOCK_MONOTONIC, &g_scan_start);
		matches_collect(completion, matches);
		g_interruptible = 0;
		if (!g_interrupted) return (1);
		g_interrupted = 0;
		matches_free(matches);
		return (0);
	}

#pragma endregion
