#pragma region "Includes"

	#include "terminal/readinput/completion.h"
	#include "internal/shell.h"
	#include "executor/function.h"
	#include "utils/utils.h"

	#include <ctype.h>
	#include <dirent.h>
	#include <fcntl.h>
	#include <pwd.h>
	#include <stdlib.h>
	#include <string.h>
	#include <sys/stat.h>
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

		// Las entradas del directorio que empiezan por prefix. Las ocultas solo con un prefijo
		// que empieza por punto, como en readline
		static void add_files(t_matches *matches, const char *directory, const char *prefix, t_file_filter filter) {
			const char	*path = directory;
			size_t		prefix_len = strlen(prefix);

			if (!path || !*path) path = ".";
			DIR *dir = opendir(path);
			if (!dir) return;

			struct dirent *entry;
			while ((entry = readdir(dir))) {
				const char *name = entry->d_name;

				if (strncmp(name, prefix, prefix_len)) continue;
				if (name[0] == '.' && prefix[0] != '.') continue;

				char		*full = path_join(directory, name);
				struct stat	info;
				int			is_directory = 0;
				int			exists = (full && !stat(full, &info));

				if (exists) is_directory = S_ISDIR(info.st_mode);
				int executable = (exists && !is_directory && !access(full, X_OK));
				free(full);

				if (filter == FILES_DIRECTORY && !is_directory) continue;
				if (filter == FILES_EXECUTABLE && !is_directory && !executable) continue;
				if (filter == FILES_COMMAND && !executable) continue;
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
			for (int i = 0; i < HASH_SIZE; ++i)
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
			for (int i = 0; i < HASH_SIZE; ++i)
				for (t_hash *entry = shell.hash[i]; entry; entry = entry->next) add_if_prefix(matches, entry->name, prefix, 0);
		}

	#pragma endregion

	#pragma region "Path"

		// Los ejecutables de cada directorio del PATH. Un directorio vacío es el actual
		static void add_path(t_matches *matches, const char *prefix) {
			const char *path = variable_scalar_get(shell.env, "PATH");
			if (!path) return;

			const char *start = path;
			while (1) {
				const char	*end = strchr(start, ':');
				size_t		len = strlen(start);

				if (end) len = (size_t)(end - start);
				char *directory = ft_strndup(start, len);
				if (directory) {
					add_files(matches, directory, prefix, FILES_COMMAND);
					free(directory);
				}

				if (!end) break;
				start = end + 1;
			}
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
			add_files(matches, NULL, prefix, FILES_DIRECTORY);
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

		static void add_users(t_matches *matches, const char *prefix) {
			struct passwd *entry;

			setpwent();
			while ((entry = getpwent())) add_if_prefix(matches, entry->pw_name, prefix, 0);
			endpwent();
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
			case COMPLETE_ALIAS:			add_aliases(matches, prefix);										break;
			case COMPLETE_BUILTIN:			add_builtins(matches, prefix);										break;
			case COMPLETE_SET_OPTION:		add_options(matches, prefix, O_SET);								break;
			case COMPLETE_SHOPT_OPTION:		add_options(matches, prefix, O_SHOPT);								break;
			case COMPLETE_BUILTIN_OPTION:	add_builtin_options(matches, completion->command, prefix);		break;
		}
		matches_finish(matches);
	}

#pragma endregion
