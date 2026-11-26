#pragma region "Includes"

	#include "executor/xtrace.h"
	#include "terminal/terminal.h"
	#include "terminal/readinput/history.h"
	#include "internal/shell.h"
	#include "internal/mail.h"
	#include "internal/localization.h"
	#include "executor/function.h"
	#include "expansion/expansion.h"
	#include "utils/utils.h"

	#include <ctype.h>
	#include <limits.h>
	#include <sys/utsname.h>
	#include <stdio.h>
	#include <sys/stat.h>
	#include <unistd.h>
	
	#define MAX_REFERENCES	100

#pragma endregion

#pragma region "Common"

	#pragma region "Specials"

		static int g_importing;		// leyendo el entorno del arranque

		char *specials_get(t_env *env, const char *key) {
			if (!env || !key) return (NULL);

			// FUNCNAME, BASH_SOURCE y BASH_LINENO salen de la pila de llamadas: sin índice, el 0
			if (function_stack_count(key) > 0) return (function_stack_get(key, 0));

			return (NULL);
		}

		void specials_set(t_env *env, const char *key, const char *value) {
			if (!env || !key) return;

			// History
			if (!strcmp(key, "HISTFILE"))			history_file_set(value);
			if (!strcmp(key, "HISTSIZE"))			history_size_set((value) ? atol(value) : 0, HIST_MEM);
			if (!strcmp(key, "HISTFILESIZE"))		history_size_set((value) ? atol(value) : 0, HIST_FILE);
			if (!strcmp(key, "HISTTIMEFORMAT"))		history_hist_timeformat_set(value);
			if (!strcmp(key, "HISTCONTROL"))		history_hist_control_set(value);
			if (!strcmp(key, "HISTIGNORE"))			history_hist_ignore_set(value);
			if (!strcmp(key, "histchars") && !g_importing) history_histchars_set(value);

			// PATH
			if (!strcmp(key, "PATH"))				hash_clear();

			// GLOBIGNORE, como sv_globignore de bash: la del entorno no cuenta hasta que se asigna,
			// y en modo privilegiado no cuenta nunca. Con algo activa dotglob
			if (!strcmp(key, "GLOBIGNORE") && !g_importing && !shell.options.privileged) {
				free(shell.globignore);
				shell.globignore = ft_strdup((value) ? value : "");
				if (value && *value) shell.options.dotglob = 1;
			}

			// Asignar OPTIND reinicia getopts, y OPTERR decide si avisa
			if (!strcmp(key, "OPTIND"))				getopts_reset(value);
			if (!strcmp(key, "OPTERR"))				getopts_opterr(value);
			if (!strcmp(key, "BASH_XTRACEFD"))		xtrace_fd_check(value);

			// IGNOREEOF o ignoreeof activan ignoreeof; las del entorno, solo en modo interactivo,
			// después de leer las opciones (ignoreeof_import)
			if ((!strcmp(key, "IGNOREEOF") || !strcmp(key, "ignoreeof")) && !g_importing) ignoreeof_variable_changed(key);

			// POSIXLY_CORRECT pone el modo POSIX (la del entorno y POSIX_PEDANTIC, en posix_import),
			// y BASH_COMPAT el nivel de compatibilidad, también la del entorno
			if (!strcmp(key, "POSIXLY_CORRECT") && !g_importing) posix_variable_changed(key);
			if (!strcmp(key, "BASH_COMPAT"))		compat_variable_changed(key);

			// El aviso de correo rehace la lista de buzones o pone el reloj en marcha
			if (!strcmp(key, "MAIL") || !strcmp(key, "MAILPATH") || !strcmp(key, "MAILCHECK")) mail_variable_changed(key);

			// LC_*, LANG, TEXTDOMAIN y TEXTDOMAINDIR cambian el locale o la traducción de $"...".
			// Las del entorno ya cuentan desde el setlocale del arranque: solo LC_ALL lo vuelve
			// a poner, con su aviso, como bash
			if (locale_variable(key) && (!g_importing || !strcmp(key, "LC_ALL") || !strncmp(key, "TEXTDOMAIN", 10))) locale_variable_changed(key);
		}

		void specials_unset(t_env *env, const char *key) {
			if (!env || !key) return;

			// History
			// Como bash: sin HISTSIZE ni HISTFILESIZE no hay límite, y sin HISTFILE no se guarda
			if (!strcmp(key, "HISTFILE"))			history_file_set(NULL);
			if (!strcmp(key, "HISTSIZE"))			history_size_unset(HIST_MEM);
			if (!strcmp(key, "HISTFILESIZE"))		history_size_unset(HIST_FILE);
			if (!strcmp(key, "HISTTIMEFORMAT"))		history_hist_timeformat_set(NULL);
			if (!strcmp(key, "HISTCONTROL"))		history_hist_control_set(NULL);
			if (!strcmp(key, "HISTIGNORE"))			history_hist_ignore_set(NULL);
			if (!strcmp(key, "histchars"))			history_histchars_set(NULL);

			// PATH
			if (!strcmp(key, "PATH"))				hash_clear();

			// Sin GLOBIGNORE, dotglob se desactiva, como en bash, salvo en modo privilegiado
			if (!strcmp(key, "GLOBIGNORE") && !shell.options.privileged) {
				free(shell.globignore);
				shell.globignore = NULL;
				shell.options.dotglob = 0;
			}

			if (!strcmp(key, "OPTIND"))				getopts_reset(NULL);
			if (!strcmp(key, "OPTERR"))				getopts_opterr(NULL);
			if (!strcmp(key, "IGNOREEOF") || !strcmp(key, "ignoreeof")) ignoreeof_variable_changed(key);
			if (!strcmp(key, "POSIXLY_CORRECT"))	posix_variable_changed(key);
			if (!strcmp(key, "BASH_COMPAT"))		compat_variable_changed(key);
			if (!strcmp(key, "MAIL") || !strcmp(key, "MAILPATH") || !strcmp(key, "MAILCHECK")) mail_variable_changed(key);

			// LC_*, LANG, TEXTDOMAIN y TEXTDOMAINDIR cambian el locale o la traducción de $"...".
			// Las del entorno ya cuentan desde el setlocale del arranque: solo LC_ALL lo vuelve
			// a poner, con su aviso, como bash
			if (locale_variable(key) && (!g_importing || !strcmp(key, "LC_ALL") || !strncmp(key, "TEXTDOMAIN", 10))) locale_variable_changed(key);
		}

		static unsigned int hash_index(const char *key);

		// Al terminar una función, sus variables locales especiales dejan ver otra vez las de
		// fuera: se aplican las que quedan, o se quitan
		void specials_restore(t_env *popped) {
			if (!popped || !shell.env) return;

			const char *names[] = { "GLOBIGNORE", "histchars", "IGNOREEOF", "ignoreeof", "POSIXLY_CORRECT", "BASH_COMPAT", "PATH", "OPTIND", "OPTERR", "MAIL", "MAILPATH", "MAILCHECK", "LANG", "LC_ALL", "LC_CTYPE", "LC_COLLATE", "LC_MESSAGES", "LC_NUMERIC", "LC_TIME", "TEXTDOMAIN", "TEXTDOMAINDIR", NULL };
			for (int i = 0; names[i]; ++i) {
				int local = 0;
				for (t_var *var = popped->variable[hash_index(names[i])]; var; var = var->next)
					if (!strcmp(var->key, names[i])) local = 1;
				if (!local) continue;

				const char *value = variable_scalar_get(shell.env, names[i]);
				if (value)	specials_set(shell.env, names[i], value);
				else		specials_unset(shell.env, names[i]);
			}
		}

	#pragma endregion

	#pragma region "Index"

		static unsigned int hash_index(const char *key) {
			if (!key) return (shell.error = E_VAR_INVALID_INDEX, 0);

			unsigned int hash = 0;

			while (*key) hash = (hash * 31) + *key++;

			return (hash % HASH_SIZE);
		}

	#pragma endregion

	#pragma region "Validate"

		int variable_validate(const char *key) {
			if (!key) return (0);

			int		ret = 0;
			size_t	len = ft_strlen(key);

			if (!len || (!isalpha(key[0]) && key[0] != '_'))	ret = 1;

			for (size_t i = 1; i < len; ++i) {
				if (!isalnum(key[i]) && key[i] != '_') {		ret = 1;		break; }
			}

			return (ret);
		}

	#pragma endregion

	#pragma region "Global"

		// El entorno global, al fondo de la cadena de las funciones
		t_env *variable_global_env(t_env *env) {
			if (env && env->global) return (env->global);
			return (env);
		}

	#pragma endregion

	#pragma region "Scopes"

		// Un ámbito nuevo encima de parent. Las búsquedas saltan los de las funciones sin variables
		// locales: con una función que se llama a sí misma miles de veces, cada orden busca IFS y
		// PIPESTATUS en todos los ámbitos
		void variable_env_link(t_env *env, t_env *parent) {
			env->parent = parent;
			env->global = variable_global_env(parent);
			env->depth = parent->depth + 1;
			env->below = parent;
			if (!parent->filled && parent->parent) env->below = parent->below;
		}

		// El siguiente ámbito en el que puede haber variables
		static t_env *env_below(const t_env *env) {
			return (env->below);
		}

		// Mete la variable en el ámbito. Si es la primera de un ámbito que no es el actual, los de
		// encima que lo saltaban dejan de hacerlo
		static void env_insert(t_env *env, t_var *var, unsigned int hash) {
			var->next = env->variable[hash];
			env->variable[hash] = var;
			if (env->filled) return;

			env->filled = 1;
			for (t_env *above = shell.env; above && above != env; above = above->parent)
				if (above->below && above->below->depth < env->depth) above->below = env;
		}

	#pragma endregion

	#pragma region "Find"

		// Mientras se busca dónde guardar, una dinámica no se recalcula, como en bash: asignar
		// RANDOM no gasta un número ni deja de ser una variable sin leer
		static int g_no_refresh;

		// Find variable by 'key'
		static t_var *variable_find(t_env *env, const char *key) {
			if (!env || !key) return (NULL);

			// Check specials first. Las de la pila (FUNCNAME...) no son variables de verdad: van de
			// solo lectura para que nada escriba en ellas, pero asignarlas no da error, como en bash,
			// porque las funciones que guardan y las asignaciones las saltan antes
			static t_var special;
			special.data.scalar = specials_get(env, key);
			if (special.data.scalar) {
				special.key = (char *)key;
				special.flags = VAR_READONLY;
				return (&special);
			}

			// Search in current environment and parents. El hash, una vez: con una función que se
			// llama a sí misma miles de veces, cada orden busca PIPESTATUS en todos los ámbitos
			unsigned int hash = hash_index(key);
			while (env) {
				t_var *var = env->variable[hash];
				while (var) {
					if (!strcmp(var->key, key)) {
						if ((var->flags & VAR_DYNAMIC) && !g_no_refresh) dynamic_refresh(var);
						return (var);
					}
					var = var->next;
				}
				env = env_below(env);
			}

			return (NULL);
		}

		// El ámbito que guarda la variable key, buscando desde env como variable_get, sin las
		// especiales ni las referencias, o NULL si no está en ninguno
		t_env *variable_scope(t_env *env, const char *key) {
			if (!key) return (NULL);

			unsigned int hash = hash_index(key);
			for (; env; env = env_below(env))
				for (const t_var *var = env->variable[hash]; var; var = var->next)
					if (!strcmp(var->key, key)) return (env);
			return (NULL);
		}

	#pragma endregion

	#pragma region "Get"

		// Como variable_get, sin recalcular una dinámica: para buscar dónde se va a guardar
		t_var *variable_get_stored(t_env *env, const char *key, int reference) {
			int held = g_no_refresh;

			g_no_refresh = 1;
			t_var *var = variable_get(env, key, reference);
			g_no_refresh = held;
			return (var);
		}

		// Find variable by 'key' (support referenced variables)
		t_var *variable_get(t_env *env, const char *key, int reference) {
			if (!env || !key) return (NULL);

			shell.error = 0;
			int count = 0;
			if (variable_validate(key)) {
				shell.error = E_VAR_IDENTIFIER;
				return (NULL);
			}

			t_var *var = variable_find(env, key);
			if (reference && var && var->flags & VAR_REFERENCE) {
				t_var*visited[HASH_SIZE] = {NULL};
				t_var *visited_var = calloc(1, sizeof(t_var));
				char *key_copy = ft_strdup(key);
				if (!key_copy || !visited_var) {
					free(key_copy);
					free(visited_var);
					variable_clear_table(visited);
					shell.error = E_NO_MEMORY;
					return (NULL);
				}
				visited_var->key = key_copy;
				unsigned int hash = hash_index(key_copy);
				visited_var->next = visited[hash];
				visited[hash] = visited_var;
				count = 1;
				while (count < MAX_REFERENCES) {
					char *target = var->data.scalar;

					// Una referencia sin valor (declare -n r) es la propia variable, como en bash:
					// r=x le da valor
					if (!target) {
						variable_clear_table(visited);
						break;
					}

					// Check target in visited
					t_var *check_var = visited[hash_index(target)];
					while (check_var) {
						if (!strcmp(check_var->key, target)) {
							variable_clear_table(visited);
							shell.error = E_VAR_CYCLE_REFERENCE;
							return (NULL);
						}
						check_var = check_var->next;
					}

					// Find target
					var = variable_find(env, target);
					if (!var || !(var->flags & VAR_REFERENCE)) {
						variable_clear_table(visited);
						break;
					}

					// Add target to visited
					visited_var = calloc(1, sizeof(t_var));
					char *target_copy = ft_strdup(target);
					if (!target_copy || !visited_var) {
						free(target_copy);
						free(visited_var);
						variable_clear_table(visited);
						shell.error = E_NO_MEMORY;
						return (NULL);
					}
					visited_var->key = target_copy;
					unsigned int hash = hash_index(target_copy);
					visited_var->next = visited[hash];
					visited[hash] = visited_var;
					count++;
				}

				if (count == MAX_REFERENCES) {
					variable_clear_table(visited);
					shell.error = E_VAR_MAX_REFERENCES;
					return (NULL);
				}
			}

			return (var);
		}

	#pragma endregion

#pragma endregion

#pragma region "Stored Value"

	// El valor que se guarda según los atributos: -i lo evalúa como una expresión aritmética (y
	// += suma la del valor anterior), y -l, -u y -c lo pasan a minúsculas, mayúsculas o con la
	// primera en mayúscula. Devuelve NULL
	// con shell.error: sin memoria, o E_VAR_ARITHMETIC si la expresión falla (ya avisada, y la
	// orden se descarta, como en bash)
	static char *stored_value(int flags, const char *old, const char *value, int append) {
		if (flags & VAR_INTEGER) {
			char	number[32];
			long	result = 0;
			long	previous = 0;

			if (append && old && arith_integer(old, &previous))	return (shell.error = E_VAR_ARITHMETIC, NULL);
			if (arith_integer(value, &result))					return (shell.error = E_VAR_ARITHMETIC, NULL);
			snprintf(number, sizeof(number), "%ld", (long)((unsigned long)result + (unsigned long)previous));
			char *stored = ft_strdup(number);
			if (!stored) shell.error = E_NO_MEMORY;
			return (stored);
		}

		char *joined = NULL;
		if (append && old)	joined = ft_strjoin(old, value, J_FREE_NONE);
		else				joined = ft_strdup(value);
		if (!joined) shell.error = E_NO_MEMORY;
		if (!joined || !(flags & (VAR_LOWER | VAR_UPPER | VAR_CAPITAL))) return (joined);

		char operator = 'L';
		if (flags & VAR_UPPER)		operator = 'U';
		if (flags & VAR_CAPITAL)	operator = 'C';
		char *converted = transform_case(joined, operator);
		if (!converted) shell.error = E_NO_MEMORY;
		free(joined);
		return (converted);
	}

#pragma endregion

#pragma region "Table"

	// Los elementos de un array van en una tabla hash propia, con la clave como texto (el índice
	// en decimal en los indexados). La de un asociativo es la de bash (hashlib.c): el hash FNV-1,
	// 1024 cubetas que se multiplican por 4 cuando hay el doble de elementos que cubetas, y cada
	// elemento nuevo al principio de su cubeta. Recorrida en orden, da las claves en el mismo
	// orden que bash. La de un indexado empieza con 16 cubetas y dobla al llenarse, y sus
	// elementos se ordenan por índice al recorrerlos. Añadir y buscar cuestan lo mismo con 10
	// elementos que con un millón. El array guarda cuántos tiene y su índice mayor, para
	// a+=(x), a[-1] y ${#a[@]}

	#define TABLE_INDEXED	16
	#define TABLE_ASSOC		1024
	#define TABLE_MAXIMUM	(1u << 30)

	#pragma region "Hash"

		// FNV-1 de 32 bits, el hash de bash
		static unsigned int table_hash(const char *key) {
			unsigned int hash = 2166136261u;

			while (*key) {
				hash *= 16777619u;
				hash ^= (unsigned char)*key++;
			}
			return (hash);
		}

		// Las cubetas son siempre una potencia de 2
		static unsigned int table_slot(const t_var *var, const char *key) {
			return (table_hash(key) & (var->buckets - 1));
		}

	#pragma endregion

	#pragma region "Create"

		// Pone en var una tabla vacía, según sea indexado o asociativo. Devuelve 1 sin memoria
		static int table_create(t_var *var) {
			unsigned int buckets = TABLE_INDEXED;
			if (var->flags & VAR_ASSOCIATIVE) buckets = TABLE_ASSOC;

			t_var **table = calloc(buckets, sizeof(t_var *));
			if (!table) return (1);

			// Una dinámica que pasa a ser array deja de serlo, como en bash: declare -a RANDOM=3
			// es un array normal, y $RANDOM da siempre 3
			var->flags &= ~VAR_DYNAMIC;
			var->data.array = table;
			var->buckets = buckets;
			var->count = 0;
			var->max_index = -1;
			return (0);
		}

	#pragma endregion

	#pragma region "Find"

		static t_var *table_find(const t_var *var, const char *key) {
			if (!var->data.array || !var->buckets) return (NULL);

			for (t_var *elem = var->data.array[table_slot(var, key)]; elem; elem = elem->next)
				if (!strcmp(elem->key, key)) return (elem);
			return (NULL);
		}

	#pragma endregion

	#pragma region "Grow"

		// Multiplica las cubetas y recoloca los elementos como bash: cada cubeta vieja se recorre
		// desde el principio y sus elementos pasan al principio de la nueva. Sin memoria se queda
		// como está: sigue funcionando, solo que más despacio
		static void table_grow(t_var *var, unsigned int factor) {
			if (var->buckets >= TABLE_MAXIMUM) return;

			unsigned int	old_buckets = var->buckets;
			t_var			**old_table = var->data.array;
			t_var			**table = calloc((size_t)old_buckets * factor, sizeof(t_var *));
			if (!table) return;

			var->data.array = table;
			var->buckets = old_buckets * factor;
			for (unsigned int i = 0; i < old_buckets; ++i) {
				t_var *elem = old_table[i];
				while (elem) {
					t_var			*next = elem->next;
					unsigned int	slot = table_slot(var, elem->key);
					elem->next = table[slot];
					table[slot] = elem;
					elem = next;
				}
			}
			free(old_table);
		}

	#pragma endregion

	#pragma region "Insert"

		// Añade un elemento que no está en la tabla, al principio de su cubeta
		static void table_insert(t_var *var, t_var *elem) {
			if (!(var->flags & VAR_ASSOCIATIVE) && var->count >= var->buckets)	table_grow(var, 2);
			if ((var->flags & VAR_ASSOCIATIVE) && var->count >= var->buckets * 2)	table_grow(var, 4);

			unsigned int slot = table_slot(var, elem->key);
			elem->next = var->data.array[slot];
			var->data.array[slot] = elem;
			var->count++;

			if (!(var->flags & VAR_ARRAY) || var->max_index == -2) return;
			long index = atol(elem->key);
			if (index > var->max_index) var->max_index = index;
		}

	#pragma endregion

	#pragma region "Lower Max"

		// Se ha quitado el índice mayor: el nuevo es el primero que se encuentre bajando. En un
		// array sin huecos está justo debajo, así que vaciarlo desde el final no lo recorre entero.
		// Tras tantos intentos como elementos queda sin calcular, para variable_array_max_index
		static void table_lower_max(t_var *var) {
			char			key[32];
			long			index = var->max_index;
			unsigned int	tries = var->count;

			var->max_index = -2;
			while (index > 0 && tries--) {
				snprintf(key, sizeof(key), "%ld", --index);
				if (table_find(var, key)) {
					var->max_index = index;
					return;
				}
			}
		}

	#pragma endregion

	#pragma region "Remove"

		// Quita el elemento de la clave y lo libera
		static void table_remove(t_var *var, const char *key) {
			if (!var->data.array || !var->buckets) return;

			t_var **link = &var->data.array[table_slot(var, key)];
			while (*link && strcmp((*link)->key, key)) link = &(*link)->next;
			if (!*link) return;

			t_var *elem = *link;
			*link = elem->next;
			var->count--;
			if (!var->count) var->max_index = -1;
			else if ((var->flags & VAR_ARRAY) && atol(elem->key) == var->max_index) table_lower_max(var);

			free(elem->key);
			free(elem->data.scalar);
			free(elem);
		}

	#pragma endregion

	#pragma region "Empty"

		// Libera todos los elementos y deja la tabla vacía, con las cubetas que tenga
		static void table_empty(t_var *var) {
			if (!var->data.array) return;

			for (unsigned int i = 0; i < var->buckets; ++i) {
				t_var *elem = var->data.array[i];
				while (elem) {
					t_var *next = elem->next;
					free(elem->key);
					free(elem->data.scalar);
					free(elem);
					elem = next;
				}
				var->data.array[i] = NULL;
			}
			var->count = 0;
			var->max_index = -1;
		}

	#pragma endregion

	#pragma region "Replace"

		// Lo mismo con un asociativo: sus elementos pasan a ser keys y values, en ese orden de
		// inserción, en una tabla nueva de buckets cubetas (una potencia de 2), como las que crean
		// get_aliasvar y get_hashcmd de bash: el orden de ${!a[@]} depende de ellas. Si ya lo
		// son, no se toca nada
		void variable_assoc_replace(t_var *var, const char **keys, const char **values, int count, unsigned int buckets) {
			if (!var || !(var->flags & VAR_ASSOCIATIVE)) return;

			int same = (var->data.array && (int)var->count == count && var->buckets == buckets);
			for (int i = 0; same && i < count; ++i) {
				const t_var *elem = table_find(var, keys[i]);
				same = (elem && elem->data.scalar && !strcmp(elem->data.scalar, values[i]));
			}
			if (same) return;

			t_var **table = calloc(buckets, sizeof(t_var *));
			if (!table) return;
			if (var->data.array) {
				table_empty(var);
				free(var->data.array);
			}
			var->data.array = table;
			var->buckets = buckets;
			var->count = 0;
			for (int i = 0; i < count; ++i) {
				t_var *elem = calloc(1, sizeof(t_var));
				elem->key = ft_strdup(keys[i]);
				elem->data.scalar = ft_strdup(values[i]);
				table_insert(var, elem);
			}
			var->flags &= ~VAR_UNASSIGNED;
		}

		// Los elementos de un array indexado pasan a ser values, del 0 al count - 1. Si ya lo son, no
		// se toca nada: una variable dinámica como DIRSTACK se rehace al leerla, y quien tenga el
		// puntero de un elemento de una lectura anterior no lee memoria liberada
		void variable_array_replace(t_var *var, const char **values, int count) {
			if (!var || !(var->flags & VAR_ARRAY)) return;

			int same = (var->data.array && (int)var->count == count);
			for (int i = 0; same && i < count; ++i) {
				char key[32];
				snprintf(key, sizeof(key), "%d", i);
				const t_var *elem = table_find(var, key);
				same = (elem && elem->data.scalar && !strcmp(elem->data.scalar, values[i]));
			}
			if (same) return;

			if (!var->data.array && table_create(var)) return;
			table_empty(var);
			for (int i = 0; i < count; ++i) {
				t_var *elem = calloc(1, sizeof(t_var));
				char key[32];
				snprintf(key, sizeof(key), "%d", i);
				elem->key = ft_strdup(key);
				elem->data.scalar = ft_strdup(values[i]);
				table_insert(var, elem);
			}
			var->flags &= ~VAR_UNASSIGNED;
		}

	#pragma endregion

	#pragma region "Count"

		int variable_array_count(const t_var *var) {
			if (!var || !(var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) || !var->data.array) return (0);
			return ((int)var->count);
		}

	#pragma endregion

	#pragma region "Max Index"

		// El índice mayor de un indexado, o -1 si no tiene elementos. Tras quitar el mayor se
		// vuelve a calcular la primera vez que se pide
		long variable_array_max_index(t_var *var) {
			if (!var || !(var->flags & VAR_ARRAY) || !var->data.array || !var->count) return (-1);
			if (var->max_index != -2) return (var->max_index);

			long max = -1;
			for (unsigned int i = 0; i < var->buckets; ++i)
				for (t_var *elem = var->data.array[i]; elem; elem = elem->next)
					if (atol(elem->key) > max) max = atol(elem->key);
			var->max_index = max;
			return (max);
		}

	#pragma endregion

#pragma endregion

#pragma region "Elements"

	#pragma region "Compare"

		static int compare_indexes(const void *a, const void *b) {
			long first = atol((*(t_var *const *)a)->key);
			long second = atol((*(t_var *const *)b)->key);

			return ((first > second) - (first < second));
		}

	#pragma endregion

	#pragma region "Elements"

		// Los elementos de un array en el orden en que bash los recorre: los indexados por índice y
		// los asociativos como su tabla hash, que es la de bash. Devuelve cuántos hay, o -1 sin memoria
		int variable_elements(const t_var *var, t_var ***elements) {
			int count = 0;

			*elements = NULL;
			if (!var || !(var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) || !var->data.array) return (0);
			count = (int)var->count;

			*elements = malloc((count + 1) * sizeof(t_var *));
			if (!*elements) return (-1);

			int index = 0;
			for (unsigned int i = 0; i < var->buckets; ++i)
				for (t_var *elem = var->data.array[i]; elem && index < count; elem = elem->next) (*elements)[index++] = elem;
			(*elements)[index] = NULL;
			count = index;

			if (!(var->flags & VAR_ASSOCIATIVE)) qsort(*elements, count, sizeof(t_var *), compare_indexes);
			return (count);
		}

	#pragma endregion

#pragma endregion

#pragma region "Integer"

	// La variable en la que se va a guardar: con local, la del entorno actual; si no, la visible
	static t_var *store_target(t_env *env, const char *key, int local) {
		shell.error = 0;
		if (!local) {
			t_var *var = variable_get_stored(env, key, 1);
			shell.error = 0;
			return (var);
		}
		for (t_var *var = env->variable[hash_index(key)]; var; var = var->next)
			if (!strcmp(var->key, key)) return (var);
		return (NULL);
	}

	// Las noassign de bash: las de la pila (FUNCNAME, BASH_ARGV...) y GROUPS. Guardar en ellas no
	// hace nada, salvo con readonly, que es el error de siempre. Devuelve -1 si no es una de
	// ellas, y si no, lo que tiene que devolver quien guarda: 0, o error con E_VAR_READONLY
	static int noassign_store(t_env *env, const char *key, int local, int error) {
		int readonly = 0;

		if (function_stack_variable(key)) readonly = (function_stack_flags(key) & VAR_READONLY) != 0;
		else {
			const t_var *var = store_target(env, key, local);
			if (!var || !(var->flags & VAR_NOASSIGN)) return (-1);
			readonly = (var->flags & VAR_READONLY) != 0;
		}
		if (readonly) return (shell.error = E_VAR_READONLY, error);
		shell.error = 0;
		return (0);
	}

	// Si guardar en key (a través de las referencias) no hace nada. read, printf -v, for, let...
	// fallan entonces sin mensaje, como en bash
	// Un elemento (GROUPS[1]) cuenta como su array
	int variable_noassign(t_env *env, const char *key) {
		if (!env || !key) return (0);

		char *name = ft_strndup(key, strcspn(key, "["));
		if (!name) return (0);
		const t_var	*var = NULL;
		int			noassign = function_stack_variable(name);
		if (!noassign) var = variable_get_stored(env, name, 1);
		shell.error = 0;
		free(name);
		return (noassign || (var && (var->flags & VAR_NOASSIGN)));
	}

	// Con declare -i, la expresión se evalúa antes de buscar dónde se guarda el valor, porque
	// puede asignar variables, también la misma (declare -i x; x='x=2, 5'). Después se guarda el
	// número, que ya no asigna nada. old es el valor al que suma +=. Devuelve 1 si hay que
	// guardar *number, 0 si no es un entero y -1 si la evaluación falla
	static int integer_first(const t_var *var, int type, const char *old, const char *value, int append, char **number) {
		int flags = type | ((var) ? (int)var->flags : 0);

		*number = NULL;
		if (!value || !(flags & VAR_INTEGER) || (var && (var->flags & VAR_READONLY))) return (0);

		*number = stored_value(VAR_INTEGER, (append) ? old : NULL, value, append);
		return ((*number) ? 1 : -1);
	}

#pragma endregion

#pragma region "Types"

	#pragma region "Scalar"

		#pragma region "Get"

			char *variable_scalar_get(t_env *env, const char *key) {
				if (!env || !key) return (NULL);

				t_var *var = variable_get(env, key, 1);
				if (!var) return (NULL);

				if (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) return (shell.error = E_VAR_INVALID_TYPE, NULL);

				return (var->data.scalar);
			}

		#pragma endregion

		#pragma region "Set"

			static int scalar_store(t_env *env, const char *key, const char *value, int append, int type, int local) {
				if (!env || !key) return (0);

				type &= (VAR_EXPORTED | VAR_READONLY | VAR_INTEGER | VAR_LOWER | VAR_UPPER | VAR_CAPITAL | VAR_TRACE);

				shell.error = 0;
				t_var *var = (local) ? NULL : variable_get(env, key, 1);
				if (shell.error) return (1);

				// Sin local, una variable nueva va al entorno global, como en bash. Con local, al actual
				if (!var && !local) env = variable_global_env(env);
				if (!var) {
					t_var *local_var = env->variable[hash_index(key)];
					while (local_var) {
						if (!strcmp(local_var->key, key)) {
							var = local_var;
							break;
						}
						local_var = local_var->next;
					}
				}

				if (var && (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)))	return (shell.error = E_VAR_INVALID_TYPE, 1);
				if (var && (var->flags & VAR_READONLY))						return (shell.error = E_VAR_READONLY, 1);

				// If doesn't exist, create new variable
				if (!var) {
					var = calloc(1, sizeof(t_var));
					if (!var) return (shell.error = E_NO_MEMORY, 1);

					var->key = ft_strdup(key);
					if (!var->key) {
						free(var);
						return (shell.error = E_NO_MEMORY, 1);
					}

					if (value) {
						var->data.scalar = stored_value(type, NULL, value, 0);
						if (!var->data.scalar) {
							free(var->key);
							free(var);
							return (1);
						}
					}

					var->flags = type;

					unsigned int hash = hash_index(key);
					env_insert(env, var, hash);

					if (value) specials_set(env, key, value);
					// local IGNOREEOF sin valor tapa la de fuera: ignoreeof se desactiva, como en bash
					if (!value && (!strcmp(key, "IGNOREEOF") || !strcmp(key, "ignoreeof"))) ignoreeof_variable_changed(key);
					return (0);
				}

				// Variable exists, update value
				if (append) {
					char *new_value = stored_value(var->flags | type, var->data.scalar, value, 1);
					if (!new_value) return (1);
					free(var->data.scalar);
					var->data.scalar = new_value;
				} else {
					char *new_value = stored_value(var->flags | type, NULL, value, 0);
					if (!new_value) return (1);
					free(var->data.scalar);
					var->data.scalar = new_value;
				}

				var->flags |= type;

				specials_set(env, key, value);
				if (var->flags & VAR_DYNAMIC) dynamic_assigned(var);

				return (0);
			}

			int variable_scalar_set(t_env *env, const char *key, const char *value, int append, int type, int local) {
				if (!env || !key) return (0);
				int stack = noassign_store(env, key, local, 1);
				if (stack >= 0) return (stack);

				t_var	*var = store_target(env, key, local);
				char	*number = NULL;
				int		integer = 0;

				// Las dinámicas que en bash tienen su propia función de asignación
				if (var && !(var->flags & VAR_READONLY)) {
					int special = dynamic_assign(var, value, append, &number);
					if (!special) return (0);
					if (special > 0) {
						int result = scalar_store(env, key, number, 0, type, local);
						free(number);
						return (result);
					}
				}

				if (!var || !(var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE))) integer = integer_first(var, type, (var) ? var->data.scalar : NULL, value, append, &number);
				if (integer < 0) return (1);
				if (!integer) return (scalar_store(env, key, value, append, type, local));

				int result = scalar_store(env, key, number, 0, type, local);
				free(number);
				return (result);
			}

		#pragma endregion

	#pragma endregion

	#pragma region "Array"

		#pragma region "Get"

			char *variable_array_get(t_env *env, const char *key, long index) {
				if (!env || !key)	return (NULL);
				if (index < 0)		return (shell.error = E_VAR_INVALID_INDEX, NULL);
				if (function_stack_count(key) > 0) return ((index > INT_MAX) ? NULL : function_stack_get(key, (int)index));

				t_var *var = variable_get(env, key, 1);
				if (!var) return (NULL);

				// If scalar and requesting index 0, return the scalar
				if (!(var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) && !index)	return (var->data.scalar);
				if (!(var->flags & VAR_ARRAY))									return (shell.error = E_VAR_INVALID_TYPE, NULL);

				// Search in array hash
				char idx_str[32];
				snprintf(idx_str, sizeof(idx_str), "%ld", index);

				t_var *elem = table_find(var, idx_str);
				if (elem) return (elem->data.scalar);
				return (NULL);
			}


		#pragma endregion

		#pragma region "Set"

			static int array_store(t_env *env, const char *key, long index, const char *value, int append, int local) {
				if (!env || !key)	return (0);
				if (index < 0)		return (shell.error = E_VAR_INVALID_INDEX, E_VAR_INVALID_INDEX);

				shell.error = 0;
				t_var *var = (local) ? NULL : variable_get(env, key, 1);
				if (shell.error) return (1);

				// Sin local, una variable nueva va al entorno global, como en bash. Con local, al actual
				if (!var && !local) env = variable_global_env(env);
				if (!var) {
					t_var *local_var = env->variable[hash_index(key)];
					while (local_var) {
						if (!strcmp(local_var->key, key)) {
							var = local_var;
							break;
						}
						local_var = local_var->next;
					}
				}

				if (var && (var->flags & VAR_ASSOCIATIVE))	return (shell.error = E_VAR_INVALID_TYPE, E_VAR_INVALID_TYPE);
				if (var && (var->flags & VAR_READONLY))		return (shell.error = E_VAR_READONLY, E_VAR_READONLY);

				// If doesn't exist, create new array variable
				if (!var) {
					var = calloc(1, sizeof(t_var));
					if (!var) return (shell.error = E_NO_MEMORY, E_NO_MEMORY);

					char *new_key = ft_strdup(key);
					if (!new_key) {
						free(var);
						return (shell.error = E_NO_MEMORY, E_NO_MEMORY);
					}
					var->key = new_key;
					var->flags = VAR_ARRAY;
					if (table_create(var)) {
						free(var->key);
						free(var);
						return (shell.error = E_NO_MEMORY, E_NO_MEMORY);
					}

					// Insert into current environment
					unsigned int hash = hash_index(key);
					env_insert(env, var, hash);
				}

				// Una escalar pasa a ser un array con su valor en el elemento 0
				if (!(var->flags & VAR_ARRAY)) {
					char *old_value = var->data.scalar;
					t_var *elem = NULL;
					if (old_value) {
						elem = calloc(1, sizeof(t_var));
						if (elem) elem->key = ft_strdup("0");
						if (!elem || !elem->key) {
							if (elem) free(elem);
							return (shell.error = E_NO_MEMORY, E_NO_MEMORY);
						}
						elem->data.scalar = old_value;
					}
					if (table_create(var)) {
						if (elem) free(elem->key);
						free(elem);
						var->data.scalar = old_value;
						return (shell.error = E_NO_MEMORY, E_NO_MEMORY);
					}
					var->flags |= VAR_ARRAY;
					if (elem) table_insert(var, elem);
				}

				// Search if element already exists
				char idx_str[32];
				snprintf(idx_str, sizeof(idx_str), "%ld", index);

				t_var *elem = table_find(var, idx_str);
				if (elem) {
					char *new_value = NULL;
					if (append)	new_value = stored_value(var->flags, elem->data.scalar, value, 1);
					else		new_value = stored_value(var->flags, NULL, value, 0);
					if (!new_value) return (shell.error);
					free(elem->data.scalar);
					elem->data.scalar = new_value;
					if (var->flags & VAR_DYNAMIC) dynamic_element_assigned(var, index, elem->data.scalar);
					return (0);
				}
				
				// Create new element
				elem = calloc(1, sizeof(t_var));
				if (!elem) return (shell.error = E_NO_MEMORY, E_NO_MEMORY);

				char *new_elem_key = ft_strdup(idx_str);
				if (!new_elem_key) {
					free(elem);
					return (shell.error = E_NO_MEMORY, E_NO_MEMORY);
				}
				elem->key = new_elem_key;
				char *new_elem_value = stored_value(var->flags, NULL, value, 0);
				if (!new_elem_value) {
					free(elem->key);
					free(elem);
					return (shell.error);
				}
				elem->data.scalar = new_elem_value;
				elem->flags = 0;
				table_insert(var, elem);
				var->flags &= ~VAR_UNASSIGNED;
				if (var->flags & VAR_DYNAMIC) dynamic_element_assigned(var, index, elem->data.scalar);

				return (0);
			}

			int variable_array_set(t_env *env, const char *key, long index, const char *value, int append, int local) {
				if (!env || !key) return (0);
				int stack = noassign_store(env, key, local, E_VAR_READONLY);
				if (stack >= 0) return (stack);

				t_var		*var = store_target(env, key, local);
				char		*number = NULL;
				const char	*old = NULL;
				if (var && (var->flags & VAR_ARRAY))	old = variable_array_get(env, key, index);
				else if (var && index == 0)				old = var->data.scalar;
				int integer = 0;
				if (!var || !(var->flags & VAR_ASSOCIATIVE)) integer = integer_first(var, 0, old, value, append, &number);
				if (integer < 0) return (shell.error);
				if (!integer) return (array_store(env, key, index, value, append, local));

				int result = array_store(env, key, index, number, 0, local);
				free(number);
				return (result);
			}

		#pragma endregion

		#pragma region "Remove"

			int variable_array_remove(t_env *env, const char *key, long index) {
				if (!env || !key)	return (0);
				if (index < 0)		return (shell.error = E_VAR_INVALID_INDEX, E_VAR_INVALID_INDEX);

				t_var *var = variable_get(env, key, 1);
				if (!var || shell.error) return (1);

				if (!(var->flags & VAR_ARRAY)) return (shell.error = E_VAR_INVALID_TYPE, E_VAR_INVALID_TYPE);

				char idx_str[32];
				snprintf(idx_str, sizeof(idx_str), "%ld", index);

				table_remove(var, idx_str);
				return (0);
			}

		#pragma endregion

		#pragma region "Values"

			// Los elementos de un array como ([0]="a" [3]="b") o ([clave]="valor" ), como declare -p
			// de bash: en el orden de variable_elements y con un espacio al final en los asociativos

			// Una clave de un asociativo, entre comillas si lleva algo que el lexer separaría
			static char *format_key(const char *key) {
				if (*key && !strpbrk(key, " \t\n\"'\\$`;&|<>()*?[]#~=%!{}")) return (ft_strdup(key));
				return (format_for_shell(key));
			}

			// El texto crece al doble: declare -p de un array de 100 000 elementos no puede copiar
			// todo lo anterior en cada uno. Sin memoria, libera el texto y lo deja a NULL
			typedef struct s_growing {
				char	*value;
				size_t	len;
				size_t	capacity;
			} t_growing;

			static void growing_add(t_growing *text, const char *piece) {
				if (!text->value || !piece) {
					free(text->value);
					text->value = NULL;
					return;
				}

				size_t len = strlen(piece);
				if (text->len + len + 1 > text->capacity) {
					size_t capacity = text->capacity * 2;
					while (text->len + len + 1 > capacity) capacity *= 2;
					char *grown = realloc(text->value, capacity);
					if (!grown) {
						free(text->value);
						text->value = NULL;
						return;
					}
					text->value = grown;
					text->capacity = capacity;
				}
				memcpy(text->value + text->len, piece, len + 1);
				text->len += len;
			}

			static char *format_elements(t_var *var) {
				t_var	**elements = NULL;
				int		count = variable_elements(var, &elements);
				if (count < 0) return (shell.error = E_NO_MEMORY, NULL);

				int			associative = (var->flags & VAR_ASSOCIATIVE) != 0;
				t_growing	text = { malloc(64), 0, 64 };
				growing_add(&text, "(");
				for (int i = 0; i < count && text.value; ++i) {
					char *key = NULL;
					if (associative)	key = format_key(elements[i]->key);
					else				key = ft_strdup(elements[i]->key);
					char *value = format_for_shell(elements[i]->data.scalar);

					if (i && !associative) growing_add(&text, " ");
					growing_add(&text, "[");
					growing_add(&text, key);
					growing_add(&text, "]=");
					growing_add(&text, value);
					if (associative) growing_add(&text, " ");
					free(key);
					free(value);
				}
				growing_add(&text, ")");
				free(elements);

				if (!text.value) shell.error = E_NO_MEMORY;
				return (text.value);
			}

			static char *format_array_values(t_var *var) {
				if (!var)						return (NULL);
				if (!(var->flags & VAR_ARRAY))	return (shell.error = E_VAR_INVALID_TYPE, NULL);
				return (format_elements(var));
			}

			char *variable_array_values(t_env *env, const char *key) {
				if (!env || !key) return (NULL);

				t_var *var = variable_get(env, key, 1);
				if (!var) return (NULL);

				if (!(var->flags & VAR_ARRAY)) return (shell.error = E_VAR_INVALID_TYPE, NULL);

				return (format_array_values(var));
			}

		#pragma endregion

	#pragma endregion

	#pragma region "Associative"

		#pragma region "Get"

			char *variable_assoc_get(t_env *env, const char *key, const char *assoc_key) {
				if (!env || !key)				return (NULL);
				if (!assoc_key || !*assoc_key)	return (shell.error = E_VAR_INVALID_INDEX, NULL);

				t_var *var = variable_get(env, key, 1);
				if (!var) return (NULL);

				if (!(var->flags & VAR_ASSOCIATIVE)) return (shell.error = E_VAR_INVALID_INDEX, NULL);

				// Search in assoc hash
				t_var *elem = table_find(var, assoc_key);
				if (elem) return (elem->data.scalar);
				return (NULL);
			}

		#pragma endregion

		#pragma region "Set"

			static int assoc_store(t_env *env, const char *key, const char *assoc_key, const char *value, int append, int local) {
				if (!env || !key )				return (0);
				if (!assoc_key || !*assoc_key)	return (shell.error = E_VAR_INVALID_INDEX, E_VAR_INVALID_INDEX);

				shell.error = 0;
				t_var *var = (local) ? NULL : variable_get(env, key, 1);
				if (shell.error) return (1);

				// Sin local, una variable nueva va al entorno global, como en bash. Con local, al actual
				if (!var && !local) env = variable_global_env(env);
				if (!var) {
					t_var *local_var = env->variable[hash_index(key)];
					while (local_var) {
						if (!strcmp(local_var->key, key)) {
							var = local_var;
							break;
						}
						local_var = local_var->next;
					}
				}

				if (var && !(var->flags & VAR_ASSOCIATIVE))	return (shell.error = E_VAR_INVALID_TYPE, E_VAR_INVALID_TYPE);
				if (var && (var->flags & VAR_READONLY))		return (shell.error = E_VAR_READONLY, E_VAR_READONLY);

				// If doesn't exist, create new associative variable
				if (!var) {
					var = calloc(1, sizeof(t_var));
					if (!var) return (shell.error = E_NO_MEMORY, E_NO_MEMORY);

					char *new_key = ft_strdup(key);
					if (!new_key) {
						free(var);
						return (shell.error = E_NO_MEMORY, E_NO_MEMORY);
					}
					var->key = new_key;
					var->flags = VAR_ASSOCIATIVE;
					if (table_create(var)) {
						free(var->key);
						free(var);
						return (shell.error = E_NO_MEMORY, E_NO_MEMORY);
					}

					// Insert into current environment
					unsigned int hash = hash_index(key);
					env_insert(env, var, hash);
				}

				t_var *elem = table_find(var, assoc_key);
				if (elem) {
					char *new_value = NULL;
					if (append)	new_value = stored_value(var->flags, elem->data.scalar, value, 1);
					else		new_value = stored_value(var->flags, NULL, value, 0);
					if (!new_value) return (shell.error);
					free(elem->data.scalar);
					elem->data.scalar = new_value;
					return (0);
				}

				// Create new element
				elem = calloc(1, sizeof(t_var));
				if (!elem) return (shell.error = E_NO_MEMORY, E_NO_MEMORY);

				char *new_elem_key = ft_strdup(assoc_key);
				if (!new_elem_key) {
					free(elem);
					return (shell.error = E_NO_MEMORY, E_NO_MEMORY);
				}
				elem->key = new_elem_key;
				char *new_elem_value = stored_value(var->flags, NULL, value, 0);
				if (!new_elem_value) {
					free(elem->key);
					free(elem);
					return (shell.error);
				}
				elem->data.scalar = new_elem_value;
				table_insert(var, elem);
				var->flags &= ~VAR_UNASSIGNED;

				return (0);
			}

			int variable_assoc_set(t_env *env, const char *key, const char *assoc_key, const char *value, int append, int local) {
				if (!env || !key) return (0);
				int stack = noassign_store(env, key, local, E_VAR_READONLY);
				if (stack >= 0) return (stack);

				t_var	*var = store_target(env, key, local);
				char	*number = NULL;
				int		integer = 0;
				// BASH_ALIASES y BASH_CMDS: el elemento va a la tabla de alias o a la de hash
				int dynamic = (var && (var->flags & VAR_DYNAMIC) && (var->flags & VAR_ASSOCIATIVE) && !(var->flags & VAR_READONLY));
				if (dynamic && assoc_key && *assoc_key) return (dynamic_assoc_assign(var, assoc_key, value, append));
				if (var && (var->flags & VAR_ASSOCIATIVE) && assoc_key && *assoc_key) {
					const char *old = variable_assoc_get(env, key, assoc_key);
					integer = integer_first(var, 0, old, value, append, &number);
				}
				if (integer < 0) return (shell.error);
				if (!integer) return (assoc_store(env, key, assoc_key, value, append, local));

				int result = assoc_store(env, key, assoc_key, number, 0, local);
				free(number);
				return (result);
			}

		#pragma endregion

		#pragma region "Remove"

			int variable_assoc_remove(t_env *env, const char *key, const char *assoc_key) {
				if (!env || !key )				return (0);
				if (!assoc_key || !*assoc_key)	return (shell.error = E_VAR_INVALID_INDEX, E_VAR_INVALID_INDEX);

				t_var *var = variable_get(env, key, 1);
				if (!var || shell.error) return (1);

				if (!(var->flags & VAR_ASSOCIATIVE)) return (shell.error = E_VAR_INVALID_TYPE, E_VAR_INVALID_TYPE);

				table_remove(var, assoc_key);
				return (0);
			}

		#pragma endregion

		#pragma region "Values"

			static char *format_assoc_values(t_var *var) {
				if (!var)								return (NULL);
				if (!(var->flags & VAR_ASSOCIATIVE))	return (shell.error = E_VAR_INVALID_TYPE, NULL);
				return (format_elements(var));
			}

			char *variable_assoc_values(t_env *env, const char *key) {
				if (!env || !key) return (NULL);

				t_var *var = variable_get(env, key, 1);
				if (!var) return (NULL);

				if (!(var->flags & VAR_ASSOCIATIVE)) return (shell.error = E_VAR_INVALID_TYPE, NULL);

				return (format_assoc_values(var));
			}

		#pragma endregion

	#pragma endregion

	#pragma region "Reference"

		#pragma region "Element"

			// El ] que equilibra el [ de text, como skipsubscript de bash: los corchetes entre
			// comillas o tras \\ no cuentan. Devuelve su posición, o 0 si no lo hay
			static size_t subscript_close(const char *text) {
				int depth = 0;

				for (size_t i = 0; text[i]; ++i) {
					char c = text[i];
					if (c == '\\' && text[i + 1]) i++;
					else if (c == '\'' || c == '"') {
						for (i++; text[i] && text[i] != c; ++i)
							if (c == '"' && text[i] == '\\' && text[i + 1]) i++;
						if (!text[i]) return (0);
					}
					else if (c == '[') depth++;
					else if (c == ']' && --depth == 0) return (i);
				}
				return (0);
			}

			// Como valid_array_reference de bash: nombre[subíndice], con un nombre válido, un
			// subíndice no vacío y el ] que lo cierra al final (a[x]] no lo es). Devuelve 1 con
			// copias del nombre y del subíndice
			int variable_array_reference(const char *text, char **name, char **subscript) {
				const char	*bracket = strchr(text, '[');
				size_t		len = ft_strlen(text);

				*name = *subscript = NULL;
				if (!bracket || bracket == text || text[len - 1] != ']' || (size_t)(bracket - text) + 2 >= len) return (0);
				if ((size_t)(bracket - text) + subscript_close(bracket) != len - 1) return (0);

				*name = ft_strndup(text, bracket - text);
				if (!*name || variable_validate(*name)) return (free(*name), *name = NULL, 0);

				*subscript = ft_strndup(bracket + 1, len - (bracket - text) - 2);
				if (!*subscript) return (free(*name), *name = NULL, 0);

				return (1);
			}

			// El nombre al que lleva una cadena de referencias (declare -n), aunque el último no
			// exista todavía o sea un elemento de un array. Sin referencia, el propio nombre. Devuelve
			// una copia
			char *variable_reference_target(t_env *env, const char *name) {
				char *target = ft_strdup(name);

				for (int depth = 0; target && depth < MAX_REFERENCES; ++depth) {
					t_var *var = variable_get_stored(env, target, 0);
					shell.error = 0;
					if (!var || !(var->flags & VAR_REFERENCE) || !var->data.scalar) break;
					free(target);
					target = ft_strdup(var->data.scalar);
				}

				return (target);
			}

			// Una referencia sin valor (declare -n r), que hace de la propia variable. NULL si no lo es
			t_var *variable_reference_empty(t_env *env, const char *name) {
				t_var *var = variable_get_stored(env, name, 0);
				shell.error = 0;
				if (!var || !(var->flags & VAR_REFERENCE) || var->data.scalar) return (NULL);
				return (var);
			}

			// Una referencia que lleva a un elemento (declare -n r='a[1]'), como en bash: el nombre del
			// array y el subíndice, que se evalúa en cada uso. Devuelve 1 si lo es
			int variable_reference_element(t_env *env, const char *name, char **base, char **subscript) {
				*base = *subscript = NULL;

				// Sin variable_get: buscar una dinámica la refresca, y RANDOM avanzaría dos veces
				t_var			*var = NULL;
				unsigned int	hash = hash_index(name);
				for (t_env *scope = env; scope && !var; scope = scope->parent) {
					for (t_var *item = scope->variable[hash]; item; item = item->next) {
						if (!strcmp(item->key, name)) { var = item; break; }
					}
				}
				if (!var || !(var->flags & VAR_REFERENCE)) return (0);

				char *target = variable_reference_target(env, name);
				int found = (target && variable_array_reference(target, base, subscript));
				free(target);

				return (found);
			}

		#pragma endregion

		#pragma region "Get"

			char *variable_reference_get(t_env *env, const char *key) {
				if (!env || !key) return (NULL);

				t_var *var = variable_get(env, key, 0);
				if (!var) return (NULL);

				if (!(var->flags & VAR_REFERENCE)) return (shell.error = E_VAR_INVALID_TYPE, NULL);

				return (var->data.scalar);
			}

		#pragma endregion

		#pragma region "Set"

			int variable_reference_set(t_env *env, const char *key, const char *value, int append, int type, int local) {
				if (!env || !key) return (0);

				type &= (VAR_EXPORTED | VAR_READONLY | VAR_INTEGER | VAR_REFERENCE);

				shell.error = 0;
				t_var *var = (local) ? NULL : variable_get(env, key, 1);
				if (shell.error) return (1);

				// Sin local, una variable nueva va al entorno global, como en bash. Con local, al actual
				if (!var && !local) env = variable_global_env(env);
				if (!var) {
					t_var *local_var = env->variable[hash_index(key)];
					while (local_var) {
						if (!strcmp(local_var->key, key)) {
							var = local_var;
							break;
						}
						local_var = local_var->next;
					}
				}

				if (var && (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)))	return (shell.error = E_VAR_INVALID_TYPE, E_VAR_INVALID_TYPE);
				if (var && (var->flags & VAR_READONLY))						return (shell.error = E_VAR_READONLY, E_VAR_READONLY);

				// If doesn't exist, create new variable
				if (!var) {
					var = calloc(1, sizeof(t_var));
					if (!var) return (shell.error = E_NO_MEMORY, E_NO_MEMORY);

					var->key = ft_strdup(key);
					if (!var->key) {
						free(var);
						return (shell.error = E_NO_MEMORY, E_NO_MEMORY);
					}

					if (value) {
						var->data.scalar = ft_strdup(value);
						if (!var->data.scalar) {
							free(var->key);
							free(var);
							return (shell.error = E_NO_MEMORY, E_NO_MEMORY);
						}
					}

					var->flags = type;

					unsigned int hash = hash_index(key);
					env_insert(env, var, hash);

					return (0);
				}

				// Variable exists, update value
				if (append) {
					char *new_value = ft_strjoin(var->data.scalar, value, J_FREE_NONE);
					if (!new_value) return (shell.error);
					free(var->data.scalar);
					var->data.scalar = new_value;
				} else {
					char *new_value = ft_strdup(value);
					if (!new_value) return (shell.error);
					free(var->data.scalar);
					var->data.scalar = new_value;
				}

				var->flags |= type;

				return (0);
			}

		#pragma endregion

		#pragma region "Del"

			int variable_reference_del(t_env *env, const char *key) {
				if (!env || !key) return (0);

				t_var *var = variable_get(env, key, 1);
				if (shell.error) return (1);

				if (var) var->flags &= ~VAR_REFERENCE;

				return (0);
			}

		#pragma endregion

	#pragma endregion

#pragma endregion

#pragma region "Export"

	#pragma region "Array"

		static char **invalid_environment(char **envp);

		char **variable_to_array(t_env *env) {
			if (!env) return (NULL);

			// Temporary hash table
			t_var *seen[HASH_SIZE] = {NULL};
			int count = 0;

			// Add to hash while counting
			for (t_env *e = env; e; e = e->parent) {
				for (int i = 0; i < HASH_SIZE; ++i) {
					t_var *var = e->variable[i];
					while (var) {
						// Una dinámica exportada lleva su valor de ahora, como en bash
						if ((var->flags & VAR_DYNAMIC) && (var->flags & VAR_EXPORTED)) dynamic_refresh(var);

						// Todas se apuntan, también las que no se exportan: una local sin exportar
						// tapa a la global del mismo nombre, como en bash. Una sin valor (local x, o
						// tras unset) no tapa nada: la de fuera sigue llegando al entorno
						int exported = (var->flags & VAR_EXPORTED && !(var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) && var->data.scalar);
						int invisible = (!(var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) && !var->data.scalar);
						if (!invisible) {

							// Check if already in hash
							int hash = hash_index(var->key);
							int already_seen = 0;

							t_var *current = seen[hash];
							while (current) {
								if (!strcmp(current->key, var->key)) {
									already_seen = 1;
									break;
								}
								current = current->next;
							}

							// If not seen, add it to the hash
							if (!already_seen) {
								t_var *entry = calloc(1, sizeof(t_var));
								if (!entry) {
									variable_clear_table(seen);
									return (shell.error = E_NO_MEMORY, NULL);
								}
								entry->key = ft_strdup(var->key);
								entry->data.scalar = NULL;
								if (exported) entry->data.scalar = ft_strjoin_sep(var->key, "=", var->data.scalar, J_FREE_NONE);
								entry->flags = VAR_NONE;
								entry->next = seen[hash];
								seen[hash] = entry;

								if (!entry->key || (exported && !entry->data.scalar)) {
									variable_clear_table(seen);
									return (shell.error = E_NO_MEMORY, NULL);
								}

								if (exported) count++;
							}
						}
						var = var->next;
					}
				}
			}

			// Allocate array
			char **array = malloc((count + 1) * sizeof(char *));
			if (!array) {
				variable_clear_table(seen);
				return (shell.error = E_NO_MEMORY, NULL);
			}

			// Extract values from hash
			int index = 0;
			for (int i = 0; i < HASH_SIZE; ++i) {
				t_var *entry = seen[i];
				while (entry) {
					if (entry->data.scalar) array[index++] = entry->data.scalar;
					t_var *next = entry->next;
					free(entry->key);
					free(entry);
					entry = next;
				}
			}
			array[index] = NULL;

			// Y las funciones de export -f, y lo que llegó en el entorno con un nombre que no vale
			array = functions_environment(array);
			if (!array) return (shell.error = E_NO_MEMORY, NULL);
			return (invalid_environment(array));
		}

	#pragma endregion

	#pragma region "Invalid Environment"

		// Lo que llega en el entorno con un nombre que no es de variable, como el invalid_env de
		// bash: no se ve ni se cambia, y pasa tal cual al entorno de los hijos
		static char		**g_invalid;
		static size_t	g_invalid_count;

		static int valid_name(const char *name) {
			if (!name || !(isalpha((unsigned char)*name) || *name == '_')) return (0);
			for (++name; *name; ++name)
				if (!(isalnum((unsigned char)*name) || *name == '_')) return (0);
			return (1);
		}

		void variable_invalid_add(const char *entry) {
			char **grown = realloc(g_invalid, (g_invalid_count + 2) * sizeof(char *));
			g_invalid = grown;
			g_invalid[g_invalid_count++] = ft_strdup(entry);
			g_invalid[g_invalid_count] = NULL;
		}

		void variable_invalid_clear(void) {
			array_free(g_invalid);
			g_invalid = NULL;
			g_invalid_count = 0;
		}

		// Se añaden al final, salvo si ya hay una entrada con el mismo nombre (una función de
		// export -f que se llama igual que una que no se importó)
		static char **invalid_environment(char **envp) {
			size_t count = 0;
			while (envp[count]) count++;

			for (size_t i = 0; i < g_invalid_count; ++i) {
				size_t	len = strcspn(g_invalid[i], "=") + 1;
				int		repeated = 0;
				for (size_t j = 0; j < count && !repeated; ++j) repeated = !strncmp(envp[j], g_invalid[i], len);
				if (repeated) continue;

				envp = realloc(envp, (count + 2) * sizeof(char *));
				envp[count++] = ft_strdup(g_invalid[i]);
				envp[count] = NULL;
			}
			return (envp);
		}

	#pragma endregion

	#pragma region "Print"

		#pragma region "Array Value"

			// Format a variable into a string
			// El valor como lo escribe set: tal cual si no lleva nada especial, entre comillas
			// simples o, con caracteres de control, como $'...'
			static char *format_for_set(const char *value) {
				int plain = !strpbrk(value, " \t\n'\"\\|&;()<>!{}*[]?^$`~#");

				for (size_t i = 0; plain && value[i]; ++i)
					if ((unsigned char)value[i] < 32 || value[i] == 127) plain = 0;
				if (plain) return (ft_strdup(value));
				return (transform_quote(value));
			}

			// Las letras de los atributos, en el orden de bash (var_attribute_string): a A i n r t x
			// y después c l u. letters tiene sitio para 16
			void variable_attribute_letters(const t_var *var, char *letters) {
				const char	*names = "aAinrtxclu";
				const int	flags[] = {VAR_ARRAY, VAR_ASSOCIATIVE, VAR_INTEGER, VAR_REFERENCE, VAR_READONLY, VAR_TRACE, VAR_EXPORTED, VAR_CAPITAL, VAR_LOWER, VAR_UPPER};
				int			len = 0;

				for (int k = 0; var && names[k]; ++k)
					if (var->flags & flags[k]) letters[len++] = names[k];
				letters[len] = '\0';
			}

			// declare -FLAGS nombre=valor (con reuse, como declare -p) o nombre=valor, como set
			static char *declaration_text(const t_var *var, int reuse) {
				char	var_type[16];
				int		j = 0;

				var_type[j++] = '-';
				variable_attribute_letters(var, var_type + 1);
				j += strlen(var_type + 1);
				if (j == 1) var_type[j++] = '-';
				var_type[j++] = ' ';
				var_type[j] = '\0';

				char *text = NULL;
				if (reuse)	text = ft_strjoin_sep("declare ", var_type, var->key, J_FREE_NONE);
				else		text = ft_strdup(var->key);
				if (!text) return (shell.error = E_NO_MEMORY, NULL);
				// 2: una escalar sin el valor, como local -F en bash
				if (reuse == 2 && !(var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE))) return (text);

				char *value = NULL;
				if (var->flags & VAR_ARRAY)				value = format_array_values((t_var *)var);
				else if (var->flags & VAR_ASSOCIATIVE)	value = format_assoc_values((t_var *)var);
				else if (var->data.scalar && reuse)		value = format_for_shell(var->data.scalar);
				else if (var->data.scalar)				value = format_for_set(var->data.scalar);

				// Un array declarado y sin asignar sale sin =(), como en bash tras declare -a, y una
				// dinámica que no se ha leído, sin valor
				if (value && (var->flags & VAR_FRESH)) {
					free(value);
					value = NULL;
				}
				if (value && (var->flags & VAR_UNASSIGNED) && !strcmp(value, "()")) {
					free(value);
					value = NULL;
				}
				if (value) text = ft_strjoin_sep(text, "=", value, J_FREE_VAL_1_3);

				if (!text) shell.error = E_NO_MEMORY;
				return (text);
			}

			// La línea de declare -p de una variable
			char *variable_declaration(const t_var *var) {
				if (!var) return (NULL);
				return (declaration_text(var, 1));
			}

			// set no muestra las dinámicas que no se han leído, y SHELLOPTS y BASHOPTS salen con las
			// opciones de ese momento, como en bash
			static int array_value(unsigned int type, char **array, size_t i, t_var *var, int reuse) {
				if (type && (var->flags & type) != type) return (0);
				if (!reuse && (var->flags & VAR_FRESH)) return (0);
				if ((var->flags & VAR_DYNAMIC) && (!strcmp(var->key, "SHELLOPTS") || !strcmp(var->key, "BASHOPTS"))) dynamic_refresh(var);

				array[i] = declaration_text(var, reuse);
				return (array[i] != NULL);
			}

		#pragma endregion

		#pragma region "Is Shadowed"

			// Check if a key has already been seen (for shadowing)
			static int is_shadowed(const char *key, t_var **seen, int count) {
				if (!key || !seen || !count) return (0);

				for (int i = 0; i < count; i++) {
					if (seen[i] && !strcmp(seen[i]->key, key)) return (1);
				}

				return (0);
			}

		#pragma endregion

		#pragma region "Compare"

			static int compare_keys(const void *a, const void *b) {
				return (strcmp((*(t_var *const *)a)->key, (*(t_var *const *)b)->key));
			}

			static int compare_keys_reverse(const void *a, const void *b) {
				return (compare_keys(b, a));
			}

			// El nombre de una línea del listado: declare -X nombre=... o nombre=...
			static size_t line_key(const char *line, const char **key) {
				if (!strncmp(line, "declare ", 8)) {
					line += 8;
					line += strcspn(line, " ");
					if (*line) line++;
				}
				*key = line;
				return (strcspn(line, "="));
			}

			static int compare_lines(const void *a, const void *b) {
				const char	*key_a, *key_b;
				size_t		len_a = line_key(*(char *const *)a, &key_a);
				size_t		len_b = line_key(*(char *const *)b, &key_b);
				int			result = strncmp(key_a, key_b, (len_a < len_b) ? len_a : len_b);

				if (result) return (result);
				return ((len_a > len_b) - (len_a < len_b));
			}

			static int compare_lines_reverse(const void *a, const void *b) {
				return (compare_lines(b, a));
			}

		#pragma endregion

		#pragma region "Print"

			void variable_print(t_env *env, unsigned int type, int sort, int local, int reuse) {
				if (!env) return;

				shell.error = 0;
				// local: solo las del entorno actual, sin romper la cadena
				t_env *last = (local) ? env : NULL;

				// First pass: count total variables
				int count = 0;
				t_env *current = env;
				while (current) {
					for (int index = 0; index < HASH_SIZE; ++index) {
						t_var *var = current->variable[index];
						while (var) {
							count++;
							var = var->next;
						}
					}
					if (current == last) break;
					current = current->parent;
				}
				if (!count) return;

				// Allocate memory for tracking seen variables
				t_var **seen = malloc(count * sizeof(t_var *));
				if (!seen) {
					shell.error = E_NO_MEMORY;
					return;
				}

				// Second pass: collect unique variables respecting shadowing
				count = 0;
				current = env;
				while (current) {
					for (int index = 0; index < HASH_SIZE; ++index) {
						t_var *var = current->variable[index];
						while (var) {
							if (!is_shadowed(var->key, seen, count) && (!type || (var->flags & type) == type))
								seen[count++] = var;
							var = var->next;
						}
					}
					if (current == last) break;
					current = current->parent;
				}
				// Las de la pila (FUNCNAME, BASH_SOURCE...) no están en las tablas: salen en el listado
				// completo y en el de los arrays, como en bash
				static const char *stack_names[] = {"BASH_ARGC", "BASH_ARGV", "BASH_LINENO", "BASH_SOURCE", "FUNCNAME", NULL};
				int with_stack = !local;

				// Create string array for printing
				char **array = malloc((count + 6) * sizeof(char *));
				if (!array) {
					free(seen);
					shell.error = E_NO_MEMORY;
					return;
				}

				// Por nombre, antes de dar formato: el texto empieza por "declare" y sus atributos
				if (sort && !with_stack) qsort(seen, count, sizeof(t_var *), (sort == SORT_REVERSE) ? compare_keys_reverse : compare_keys);

				// Third pass: format variables
				int i = 0;
				for (int j = 0; j < count; ++j) {
					i += array_value(type, array, i, seen[j], reuse);
					if (shell.error) {
						array[i] = NULL;
						array_free(array);
						free(seen);
						shell.error = E_NO_MEMORY;
						return ;
					}
				}
				for (int j = 0; with_stack && stack_names[j]; ++j) {
					char *line = function_stack_listing(stack_names[j], reuse, type);
					if (line) array[i++] = line;
				}
				array[i] = NULL;
				if (sort && with_stack) qsort(array, i, sizeof(char *), (sort == SORT_REVERSE) ? compare_lines_reverse : compare_lines);


				// Print
				if (array && array[0]) {
					print(STDOUT_FILENO, NULL, P_RESET);

					for (int j = 0; array[j]; ++j) {
						print(STDOUT_FILENO, array[j], P_JOIN);
						print(STDOUT_FILENO, "\n",     P_JOIN);
					}

					print(STDOUT_FILENO, NULL, P_PRINT);
				}

				// Cleanup
				free(seen);
				array_free(array);
			}

		#pragma endregion

	#pragma endregion

#pragma endregion

#pragma region "Delete"

	#pragma region "Free"

		static void variable_free(t_var *var) {
			if (!var) return;

			free(var->key);
			if (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) {
				table_empty(var);
				free(var->data.array);
			} else {
				free(var->data.scalar);
			}

			free(var);
		}

	#pragma endregion

	#pragma region "Make Unset"

		// Deja la variable declarada pero sin valor ni atributos, como el unset de una local en
		// bash: sigue tapando a la de fuera hasta que vuelve la función
		void variable_make_unset(t_var *var) {
			if (!var) return;

			if (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) {
				table_empty(var);
				free(var->data.array);
			} else {
				free(var->data.scalar);
			}
			var->data.scalar = NULL;
			var->buckets = 0;
			var->count = 0;
			var->max_index = -1;
			var->flags = VAR_NONE;
		}

	#pragma endregion

	#pragma region "Array Clear"

		// Deja un array sin elementos, o convierte en uno vacío una escalar, sin perder los
		// atributos: a=(...) sustituye los elementos y conserva -A, -i o la exportación
		int variable_array_clear(t_env *env, const char *key) {
			int stack = noassign_store(env, key, 0, 1);
			if (stack >= 0) return (stack);
			t_var *var = variable_get(env, key, 1);
			if (!var) return (0);
			if (var->flags & VAR_READONLY) return (shell.error = E_VAR_READONLY, 1);

			if (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) {
				if (var->data.array)		table_empty(var);
				else if (table_create(var))	return (shell.error = E_NO_MEMORY, 1);
			} else {
				char *old_value = var->data.scalar;
				if (table_create(var)) return (shell.error = E_NO_MEMORY, 1);
				free(old_value);
				var->flags |= VAR_ARRAY;
			}

			var->flags &= ~VAR_UNASSIGNED;
			return (0);
		}

	#pragma endregion

	#pragma region "Array Convert"

		// declare -a y -A sobre una variable: una escalar pasa a ser el elemento 0. Un array del
		// otro tipo no se puede convertir, como en bash
		int variable_array_convert(t_env *env, const char *key, int associative) {
			// Las de la pila no se convierten; GROUPS, sí, como cualquier array
			if (function_stack_variable(key)) {
				if (function_stack_flags(key) & VAR_READONLY) return (shell.error = E_VAR_READONLY, 1);
				return (0);
			}
			t_var *var = variable_get(env, key, 1);
			if (!var) return (0);

			int wanted = VAR_ARRAY;
			int other = VAR_ASSOCIATIVE;
			if (associative) {
				wanted = VAR_ASSOCIATIVE;
				other = VAR_ARRAY;
			}
			if (var->flags & wanted) return (0);
			if (var->flags & other) return (shell.error = E_VAR_INVALID_TYPE, 1);

			char	*old_value = var->data.scalar;
			t_var	*elem = NULL;
			if (old_value) {
				elem = calloc(1, sizeof(t_var));
				if (elem) elem->key = ft_strdup("0");
				if (!elem || !elem->key) {
					free(elem);
					return (shell.error = E_NO_MEMORY, 1);
				}
				elem->data.scalar = old_value;
			}
			var->flags |= wanted;
			if (table_create(var)) {
				var->flags &= ~wanted;
				if (elem) free(elem->key);
				free(elem);
				var->data.scalar = old_value;
				return (shell.error = E_NO_MEMORY, 1);
			}

			// Sin valor, queda declarado pero sin asignar: declare -p lo muestra sin =(), como bash
			if (elem) table_insert(var, elem);
			if (!old_value) var->flags |= VAR_UNASSIGNED;
			return (0);
		}

	#pragma endregion

	#pragma region "Unset"

		int variable_unset(t_env *env, const char *key, int reference) {
			if (!env || !key) return (0);

			t_var *var = variable_get(env, key, reference);
			if (!var || shell.error) return (1);

			char			*last_key = var->key;
			unsigned int	hash = hash_index(last_key);

			while (env) {
				var = env->variable[hash];
				t_var *prev = NULL;

				while (var) {
					if (!strcmp(var->key, last_key)) {
						if (var->flags & VAR_READONLY) return (shell.error = E_VAR_READONLY, E_VAR_READONLY);

						if (prev)	prev->next = var->next;
						else		env->variable[hash] = var->next;

						// last_key es el nombre de var: se usa antes de liberarla
						specials_unset(env, last_key);
						variable_free(var);

						return (0);
					}
					prev = var;
					var = var->next;
				}
				env = env_below(env);
			}

			return (0);
		}

	#pragma endregion

	#pragma region "Clear Table"

		void variable_clear_table(t_var **table) {
			for (int i = 0; i < HASH_SIZE; ++i) {
				t_var *var = table[i];
				while (var) {
					t_var *next = var->next;
					variable_free(var);
					var = next;
				}
				table[i] = NULL;
			}
		}

	#pragma endregion

	#pragma region "Clear"

		void variable_clear(t_env *env) {
			if (!env) return;

			variable_clear_table(env->variable);
			if (env->parent) variable_clear(env->parent);
		}

	#pragma endregion

#pragma endregion

#pragma region "Initialize"

	#pragma region "From Array"

		// Cada nombre=valor del entorno es una variable exportada, con el valor tal cual. Las de
		// un nombre que no vale (a-b=1) no son variables, pero pasan a los hijos, como en bash;
		// las funciones (BASH_FUNC_) las mira functions_import
		void variable_from_array(t_env *env, const char **array) {
			if (!env || !array) return;

			g_importing = 1;
			for (size_t i = 0; array[i]; i++) {
				const char *equals = strchr(array[i], '=');
				if (!equals) continue;

				char *key = ft_strndup(array[i], equals - array[i]);
				if (!valid_name(key)) {
					if (strncmp(key, "BASH_FUNC_", 10)) variable_invalid_add(array[i]);
				}
				else variable_scalar_set(env, key, equals + 1, 0, VAR_EXPORTED, 0);
				free(key);
			}
			g_importing = 0;
		}

	#pragma endregion

	// exported, readonly, integer, force, free_value
	static void default_add(t_env *env, const char *key, char *value, int type, int force, int free_value) {
		if (!env || !key || !value) return;

		if (force || !variable_get(env, key, 1)) variable_scalar_set(env, key, value, 0, type, 0);
		if (free_value) free(value);
	}

	#pragma region "Shell Defaults"

		// PWD como bash: la del entorno si es una ruta absoluta al directorio actual, y si no, la
		// de getcwd. Siempre exportada
		static void default_pwd(t_env *env) {
			const char	*inherited = variable_scalar_get(env, "PWD");
			struct stat	pwd_info;
			struct stat	cwd_info;

			if (inherited && inherited[0] == '/' && !stat(inherited, &pwd_info) && !stat(".", &cwd_info)
				&& pwd_info.st_dev == cwd_info.st_dev && pwd_info.st_ino == cwd_info.st_ino) {
				variable_scalar_set(env, "PWD", inherited, 0, VAR_EXPORTED, 0);
				return;
			}

			char *cwd = getcwd(NULL, 0);
			if (cwd) variable_scalar_set(env, "PWD", cwd, 0, VAR_EXPORTED, 0);
			free(cwd);
		}

		// SHLVL sube uno y se exporta. Un valor que no es un número cuenta como 0
		static void default_shlvl(t_env *env) {
			const char	*inherited = variable_scalar_get(env, "SHLVL");
			long		level = 0;
			char		*end = NULL;

			if (inherited && *inherited) {
				level = strtol(inherited, &end, 10);
				if (*end || level < 0) level = 0;
			}

			char value[32];
			snprintf(value, sizeof(value), "%ld", level + 1);
			variable_scalar_set(env, "SHLVL", value, 0, VAR_EXPORTED, 0);
		}

		// HOSTNAME, HOSTTYPE, OSTYPE, MACHTYPE, SHELL y TERM, si no vienen del entorno, como bash:
		// el nombre de la máquina, su arquitectura, el sistema, los tres juntos como un triplete de
		// GNU, el shell del usuario en /etc/passwd (o /bin/sh) y dumb
		static char g_triplet[512];		// MACHTYPE calculada, para SH42_VERSINFO

		static void default_system(t_env *env) {
			struct utsname	system;
			char			host[256] = "";
			int				known = !uname(&system);

			if (gethostname(host, sizeof(host) - 1)) host[0] = '\0';
			host[sizeof(host) - 1] = '\0';

			#if defined(__linux__) && defined(__GLIBC__)
				const char *os = "linux-gnu";
			#elif defined(__linux__)
				const char *os = "linux";
			#else
				const char *os = (known) ? system.sysname : "unknown";
			#endif
			const char *machine = (known) ? system.machine : "unknown";
			int			pc = (!strcmp(machine, "x86_64") || (machine[0] == 'i' && !strcmp(machine + 2, "86")));
			char		*triplet = g_triplet;
			snprintf(triplet, sizeof(g_triplet), "%s-%s-%s", machine, (pc) ? "pc" : "unknown", os);

			default_add(env, "HOSTNAME", host, VAR_NONE, 0, 0);
			default_add(env, "HOSTTYPE", (char *)machine, VAR_NONE, 0, 0);
			default_add(env, "OSTYPE", (char *)os, VAR_NONE, 0, 0);
			default_add(env, "MACHTYPE", triplet, VAR_NONE, 0, 0);

			if (!variable_get(env, "SHELL", 1)) {
				t_userinfo *user = get_userinfo_by_id((int)getuid());
				const char *login = (user && user->shell && *user->shell) ? user->shell : "/bin/sh";
				variable_scalar_set(env, "SHELL", login, 0, VAR_NONE, 0);
				free_user(user);
			}
			default_add(env, "TERM", "dumb", VAR_NONE, 0, 0);
			shell.error = 0;
		}

		// Lo que bash crea al arrancar si no viene en el entorno: PATH por defecto sin exportar,
		// OLDPWD exportada y sin valor, PWD, SHLVL e IFS
		static void shell_defaults(t_env *env) {
			default_pwd(env);
			default_shlvl(env);
			default_system(env);
			if (!variable_get(env, "PATH", 1))		variable_scalar_set(env, "PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin", 0, VAR_NONE, 0);
			if (!variable_get(env, "OLDPWD", 1))	variable_scalar_set(env, "OLDPWD", NULL, 0, VAR_EXPORTED, 0);
			// IFS existe siempre con el valor por defecto, como en bash: el del entorno no cuenta,
			// pero sí que venga exportada. Sin ella, old=$IFS; IFS=,; IFS=$old la dejaba vacía
			variable_scalar_set(env, "IFS", " \t\n", 0, VAR_NONE, 0);
		}

	#pragma endregion

	// SH42_VERSINFO, como BASH_VERSINFO: un array de solo lectura con la versión mayor, la menor,
	// el parche, la compilación, el estado y MACHTYPE. La del entorno no cuenta
	static void default_versinfo(t_env *env) {
		int		major = 0, minor = 0;
		char	numbers[2][16];

		sscanf(VERSION, "%d.%d", &major, &minor);
		snprintf(numbers[0], sizeof(numbers[0]), "%d", major);
		snprintf(numbers[1], sizeof(numbers[1]), "%d", minor);
		const char *values[6] = {numbers[0], numbers[1], "0", "1", "release", g_triplet};

		variable_unset(env, "SH42_VERSINFO", 0);
		for (int i = 0; i < 6; ++i) variable_array_set(env, "SH42_VERSINFO", i, values[i], 0, 0);
		t_var *var = variable_get_stored(env, "SH42_VERSINFO", 0);
		if (var) var->flags = VAR_ARRAY | VAR_READONLY;
		shell.error = 0;
	}

	// Una ruta hecha absoluta con el directorio actual, sin . ni .. (resolve_path). Al arrancar
	// todavía no hay shell.dirs.cwd
	static char *absolute_path(const char *path) {
		if (path[0] == '/') return (resolve_path(path));

		char *cwd = getcwd(NULL, 0);
		if (!cwd) return (NULL);
		char *joined = ft_strjoin_sep(cwd, "/", path, J_FREE_NONE);
		free(cwd);
		char *resolved = resolve_path(joined);
		free(joined);
		return (resolved);
	}

	// La ruta completa del shell, como get_bash_name: el nombre con el que se le llamó (sin el -
	// de un login) hecho absoluto si lleva /, y si no, el primer ejecutable con ese nombre en el
	// PATH. Si no se encuentra, el nombre tal cual
	static char *shell_path(void) {
		const char	*name = shell.name_exec;
		char		*path = NULL;

		if (strchr(name, '/')) path = absolute_path(name);
		else {
			const char *paths = variable_scalar_get(shell.env, "PATH");
			while (paths && !path) {
				// Un elemento vacío es el directorio actual
				size_t		len = strcspn(paths, ":");
				char		*dir = ft_strndup(paths, len);
				char		*file = NULL;
				struct stat	info;
				if (dir && !*dir) dir = ft_strjoin(dir, ".", J_FREE_VAL_1);
				if (dir) file = ft_strjoin_sep(dir, "/", name, J_FREE_NONE);
				if (file && !stat(file, &info) && S_ISREG(info.st_mode) && !access(file, X_OK)) path = absolute_path(file);
				free(file);
				free(dir);
				paths += len;
				if (*paths)	paths++;
				else		paths = NULL;
			}
		}
		shell.error = 0;
		if (!path) path = ft_strdup(name);
		return (path);
	}

	int variable_initialize(t_env *env, const char **envp) {
		if (!env) return (0);

		variable_from_array(env, envp);
		shell_defaults(env);

		// Shell
		default_add(env,		"SH42",				shell_path(),					VAR_NONE,					1, 1);		//	Como BASH: la ruta del binario, siempre la calculada
		default_add(env,		"BASH_SUBSHELL",	"0",							VAR_NONE,					1, 0);		//	Lo sube spawn en cada hijo, como bash
		default_add(env,		"SH42_VERSION",		VERSION,						VAR_NONE,					1, 0);		//	Como BASH_VERSION, siempre la de 42sh
		default_versinfo(env);
		default_add(env,		"OPTIND",			"1",							VAR_INTEGER,				1, 0);		//	getopts, como en bash
		default_add(env,		"OPTERR",			"1",							VAR_NONE,					1, 0);
		default_add(env,		"PPID",				ft_itoa(shell.parent_pid),		VAR_INTEGER | VAR_READONLY,	1, 1);		//	De solo lectura, como en bash

		// LINES y COLUMNS no se crean al arrancar: las pone el editor al empezar y checkwinsize
		// tras cada trabajo, como en bash

		// COMP_WORDBREAKS, siempre con el valor de bash (la del entorno solo deja la exportación),
		// con @ mientras hostcomplete está activa
		default_add(env,		"COMP_WORDBREAKS",	(shell.options.hostcomplete) ? " \t\n\"'@><=;|&(:" : " \t\n\"'><=;|&(:",	VAR_NONE,	1, 0);
		dynamic_initialize(env);
		default_add(env,		"UID",				ft_itoa(shell.uid),				VAR_INTEGER | VAR_READONLY,	1, 1);		//	De solo lectura, como en bash
		default_add(env,		"EUID",				ft_itoa(shell.euid),			VAR_INTEGER | VAR_READONLY,	1, 1);		//	De solo lectura, como en bash

		// Prompt: PS1 y PS2 los pone el modo interactivo (prompt_initialize); PS4 siempre, como bash
		default_add(env,		"PS4",				"+ ",							VAR_NONE,					0, 0);
		//	BASH_COMMAND																										//	Can be modified, but expand dinamic value (dont create on startup)

		return (0);
	}

#pragma endregion

#pragma region "Information"

	//	VARIABLES
	//
	// Readonly	La variable es de solo lectura. No se puede modificar ni eliminar.
	// Exported	La variable está exportada al entorno y será visible para procesos hijo.
	// Integer	La variable solo almacena valores numéricos (realiza cálculos automáticamente).

	//	42HISTCMD			la crea al cargar el historial y le asigna el numero de evento actual (readonly)
	//	42HISTSIZE			1000
	//	42HISTFILESIZE		2000
	//	42HISTCONTROL		ignorespace:ignoredups:ignoreboth:erasedups
	//	42HISTFILE			~/.42sh_history


	//	VARIABLES DINAMICAS (no se añaden a la lista de variables)

	//	$$				Current process PID
	//	$!				Last background process PID
	//	EPOCHSECONDS
	//	EPOCHREALTIME
	//	SECONDS
	//	BASH_COMMAND	Contiene el comando que está siendo ejecutado en ese momento.
	//	$?				Código de salida del último comando ejecutado.
	//	$#				Número de argumentos pasados al script o función.
	//	$@ y $*			Lista de todos los argumentos pasados al script o función.
	//	$0				Nombre del script o shell en ejecución.


	//	HISTCMD			Número del comando actual en el historial.
	//	HISTFILESIZE	Número máximo de líneas permitidas en el archivo del historial.
	//	HISTSIZE		Número máximo de líneas guardadas en el historial de la sesión.

	//	BASH_VERSION	La versión de Bash que estás ejecutando.
	//	BASHPID			PID del proceso del shell actual.
	//	PPID			Parent process PID.

	//	COLUMNS			Número de columnas del terminal.
	//	LINES			Número de líneas del terminal.

	//	UID y EUID		El UID (User ID) y EUID (Effective User ID) del usuario que ejecuta el shell.
	//	PS1, PS2, PS4	Variables relacionadas con los prompts del shell.

	// var=(valor1 valor2) 							# crea array numerado [0]=valor1 [1]=valor2
	// var=([3]=valor1 [5]=valor2)  				# crea array numerado [3]=valor1 [5]=valor2
	// declare -a var=([3]=valor1 [5]=valor2)  		# crea array numerado [3]=valor1 [5]=valor2
	// declare -A var=([key1]=valor1 [key2]=valor2)	# crea array asociativo

#pragma endregion


	// Nueva idea:
	//
	// Funcion que pasandole una asignacion, detecta si tiene [] y devuelva el indice como char *
	// Funcion que pasandole value, devuelva lista con indices y values (para cuando es =(...))
	// Si key tiene indice [] y asignacion tambien: 'cannot assign list to array member'

	// Entonces una funcion que le pasas el arg y te devuelve key, indices y values 
	// o key, indice 0 y value si no tiene indices


	// Tendría que detectar [ y si el caracter anterior no es isspace o es ([ y buscando el final (cumpliendo contextos) termina en ]= entonces es un indice
	// Todo esto se hace en el parseo, de forma que cuando llega como argumento, tenemos algo... no se que, pero algo
	// Quién me mandaría meterme en ese lío

