#pragma region "Includes"

	#include "executor/executor.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

#pragma endregion

#pragma region "Table"

	// La tabla es la de bash (hashed_filenames, de hashlib.c): 256 cubetas con FNV-1, cada orden
	// nueva al principio de su cubeta, y al llegar al doble de entradas que cubetas, cuatro veces
	// más cubetas, recorriendo las de antes en orden. Así hash y BASH_CMDS las listan en el mismo
	// orden que bash. Vaciarla no le quita cubetas, como hash_flush
	#define HASH_INITIAL_BUCKETS	256

	static unsigned int hash_string(const char *key) {
		unsigned int hash = 2166136261u;

		while (key && *key) {
			hash *= 16777619u;
			hash ^= (unsigned char)*key++;
		}
		return (hash);
	}

	static unsigned int hash_index(const char *key) {
		return (hash_string(key) & (shell.hash_buckets - 1));
	}

	// Cuatro veces más cubetas, como hash_rehash
	static void hash_grow(void) {
		unsigned int	size = shell.hash_buckets * 4;
		t_hash			**table = calloc(size, sizeof(t_hash *));

		for (unsigned int j = 0; j < shell.hash_buckets; ++j) {
			t_hash *next = NULL;
			for (t_hash *item = shell.hash[j]; item; item = next) {
				next = item->next;
				unsigned int i = hash_string(item->name) & (size - 1);
				item->next = table[i];
				table[i] = item;
			}
		}
		free(shell.hash);
		shell.hash = table;
		shell.hash_buckets = size;
	}

	// Una entrada nueva al principio de su cubeta, después de crecer si hace falta
	static void hash_insert(t_hash *entry) {
		if (!shell.hash) {
			shell.hash_buckets = HASH_INITIAL_BUCKETS;
			shell.hash = calloc(shell.hash_buckets, sizeof(t_hash *));
		}
		if (shell.hash_count >= shell.hash_buckets * 2) hash_grow();

		unsigned int index = hash_index(entry->name);
		entry->next = shell.hash[index];
		shell.hash[index] = entry;
		shell.hash_count++;
	}

#pragma endregion

#pragma region "Get"

	t_hash *hash_find(const char *name, int no_hit) {
		if (!name || !shell.hash) return (NULL);

		t_hash *hash = shell.hash[hash_index(name)];
		for (; hash; hash = hash->next) {
			if (!strcmp(hash->name, name)) {
				if (!no_hit) hash->hits++;
				return (hash);
			}
		}

		return (NULL);
	}

	char *hash_get(const char *name, int no_hit) {
		t_hash *hash = hash_find(name, no_hit);

		return ((hash) ? hash->path : NULL);
	}

#pragma endregion

#pragma region "Add"

	// Como hashed_filenames de bash: la tabla existe desde que se guarda la primera orden, y
	// vaciarla no la borra. hash -d solo avisa de un nombre que falta si ya existe
	static int hash_created = 0;

	int hash_exists() {
		return (hash_created);
	}

	int hash_add_path(const char *name, const char *path) {
		shell.error = 0;
		if (!name || !path) return (1);

		t_hash *hash = hash_find(name, 1);
		if (hash) {
			free(hash->path);
			hash->path = ft_strdup(path);
			if (!hash->path) {
				hash_delete(name);
				return (shell.error = E_NO_MEMORY, 1);
			}

			return (0);
		}

		t_hash *new_hash = calloc(1, sizeof(t_hash));
		if (!new_hash) return (shell.error = E_NO_MEMORY, 1);
		
		new_hash->name = ft_strdup(name);
		new_hash->path = ft_strdup(path);
		if (!new_hash->name || !new_hash->path) {
			free(new_hash->name);
			free(new_hash->path);
			free(new_hash);
			return (shell.error = E_NO_MEMORY, 1);
		}
		
		hash_insert(new_hash);
		hash_created = 1;

		return (0);
	}

	int hash_add(const char *path) {
		shell.error = 0;
		if (!path) return (1);

		// Un nombre se busca en el PATH como al ejecutarlo, también con EXECIGNORE
		const char	*path_value = variable_scalar_get(shell.env, "PATH");
		char		*final_path = NULL;
		shell.error = 0;
		if (!strchr(path, '/') && path_value && *path_value)	final_path = command_path(path, path_value);
		else												final_path = path_find_first(path, NULL);
		if (!final_path) return (shell.error = E_HASH_NOT_FOUND, 1);

		if (access(final_path, X_OK) == -1 || is_directory(final_path)) {
			free(final_path);
			return (shell.error = E_HASH_NOT_FOUND, 1);
		}

		char *name = strrchr(final_path, '/');
		if (!name || !*(name++)) {
			free(final_path);
			return (1);
		}

		t_hash *hash = hash_find(name, 1);
		if (hash) {
			free(hash->path);
			hash->path = final_path;
			return (0);
		}

		t_hash *new_hash = calloc(1, sizeof(t_hash));
		if (!new_hash) {
			free(final_path);
			return (shell.error = E_NO_MEMORY, 1);
		}
		
		new_hash->name = ft_strdup(name);
		new_hash->path = final_path;
		if (!new_hash->name) {
			free(new_hash->name);
			free(new_hash->path);
			free(new_hash);
			return (shell.error = E_NO_MEMORY, 1);
		}
		
		hash_insert(new_hash);
		hash_created = 1;

		return (0);
	}

#pragma endregion

#pragma region "Delete"

	#pragma region "Delete"

		int hash_delete(const char *name) {
			if (!name || !shell.hash) return (1);

			unsigned int index = hash_index(name);
			t_hash *hash = shell.hash[index];
			t_hash *prev = NULL;

			while (hash) {
				if (!strcmp(hash->name, name)) {
					if (prev)	prev->next = hash->next;
					else		shell.hash[index] = hash->next;
					free(hash->name);
					free(hash->path);
					free(hash);
					shell.hash_count--;
					return (0);
				}
				prev = hash;
				hash = hash->next;
			}
			
			return (1);
		}

	#pragma endregion

	#pragma region "Clear"

		void hash_clear() {
			for (unsigned int index = 0; shell.hash && index < shell.hash_buckets; ++index) {
				t_hash *hash = shell.hash[index];
				while (hash) {
					t_hash *next = hash->next;
					free(hash->name);
					free(hash->path);
					free(hash);
					hash = next;
				}
				shell.hash[index] = NULL;
			}
			shell.hash_count = 0;
		}

		// Al salir, también las cubetas
		void hash_destroy(void) {
			hash_clear();
			free(shell.hash);
			shell.hash = NULL;
			shell.hash_buckets = 0;
		}

	#pragma endregion

#pragma endregion

#pragma region "Print"

	#pragma region "Contains Spaces"

		static int contains_spaces(const char *value) {
			if (!value) return (0);

			for (const char *c = value; *c; ++c) {
				if (isspace((unsigned char)*c)) return (1);
			}

			return (0);
		}

	#pragma endregion

	#pragma region "Print"

		int hash_print(char *name, int reusable, int print_name) {
			int printed = shell.error = 0;
			print(STDOUT_FILENO, NULL, P_RESET);

			if (name) {
				if (reusable) {
					t_hash *hash = hash_find(name, 1);
					if (hash) {
						print(STDOUT_FILENO, "builtin hash -p ", P_JOIN);
						if (contains_spaces(hash->path))	print(STDOUT_FILENO, ft_strjoin_sep("'", hash->path, "'", J_FREE_NONE), P_FREE_JOIN);
						else								print(STDOUT_FILENO, hash->path, P_JOIN);
						print(STDOUT_FILENO, " ", P_JOIN);
						if (contains_spaces(hash->name))	print(STDOUT_FILENO, ft_strjoin_sep("'", hash->name, "'", J_FREE_NONE), P_FREE_JOIN);
						else								print(STDOUT_FILENO, hash->name, P_JOIN);
						print(STDOUT_FILENO, "\n", P_JOIN);
						printed = 1;
					}
				} else {
					t_hash *hash = hash_find(name, 1);
					if (hash) {
						if (print_name) {
							print(STDOUT_FILENO, hash->name, P_JOIN);
							print(STDOUT_FILENO, "\t", P_JOIN);
							print(STDOUT_FILENO, hash->path, P_JOIN);
							print(STDOUT_FILENO, "\n", P_JOIN);
						} else {
							print(STDOUT_FILENO, hash->path, P_JOIN);
							print(STDOUT_FILENO, "\n", P_JOIN);
						}
						printed = 1;
					}
				}
			} else {
				if (reusable) {
					for (unsigned int index = 0; index < shell.hash_buckets; ++index) {
						t_hash *hash = shell.hash[index];
						for (; hash; hash = hash->next) {
							print(STDOUT_FILENO, "builtin hash -p ", P_JOIN);
							if (contains_spaces(hash->path))	print(STDOUT_FILENO, ft_strjoin_sep("'", hash->path, "'", J_FREE_NONE), P_FREE_JOIN);
							else								print(STDOUT_FILENO, hash->path, P_JOIN);
							print(STDOUT_FILENO, " ", P_JOIN);
							if (contains_spaces(hash->name))	print(STDOUT_FILENO, ft_strjoin_sep("'", hash->name, "'", J_FREE_NONE), P_FREE_JOIN);
							else								print(STDOUT_FILENO, hash->name, P_JOIN);
							print(STDOUT_FILENO, "\n", P_JOIN);
							printed = 1;
						}
					}
				} else {
					int title = 0;
					for (unsigned int index = 0; index < shell.hash_buckets; ++index) {
						t_hash *hash = shell.hash[index];
						for (; hash; hash = hash->next) {
							if (hash->name && hash->path) {
								if (!title) {
									title = 1;
									print(STDOUT_FILENO, "hits\tcommand\n", P_JOIN);
								}
								char hit_buf[20];
								snprintf(hit_buf, sizeof(hit_buf), "%4d\t", hash->hits);
								print(STDOUT_FILENO, hit_buf, P_JOIN);
								print(STDOUT_FILENO, hash->path, P_JOIN);
								print(STDOUT_FILENO, "\n", P_JOIN);
								printed = 1;
							}
						}
					}
				}
			}

			// -1 si falla la escritura
			if (printed) return ((print(STDOUT_FILENO, NULL, P_PRINT)) ? -1 : 0);
				
			return (1);
		}

	#pragma endregion

#pragma endregion
