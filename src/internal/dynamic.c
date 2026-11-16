#pragma region "Includes"

	#include "expansion/expansion.h"
	#include "internal/shell.h"
	#include "terminal/readinput/history.h"
	#include "utils/utils.h"

	#include <errno.h>
	#include <stdint.h>
	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>
	#include <sys/random.h>
	#include <sys/time.h>
	#include <time.h>
	#include <unistd.h>

#pragma endregion

// Variables dinámicas, como en bash: su valor se calcula al leerlas. Son variables normales
// con VAR_DYNAMIC, así que unset les quita lo especial y después se comportan como cualquier
// otra. El valor vive en un bloque de tamaño fijo que se reescribe en su sitio: quien tenga
// todavía el puntero de una lectura anterior no lee memoria liberada
// Hasta que se leen o se asignan, el listado de declare las muestra sin valor y set no las
// muestra, como en bash (VAR_FRESH). SHELLOPTS y BASHOPTS tienen siempre su valor
//	SECONDS			segundos desde el arranque, o desde que se asignó, más lo asignado. No es
//					entera hasta que se lee, como en bash: antes, SECONDS=1+1 cuenta desde 0
//	RANDOM			el generador de bash (Park-Miller); asignarlo lo siembra
//	SRANDOM			32 bits de getrandom
//	EPOCHSECONDS	segundos desde la época; las asignaciones no cuentan
//	EPOCHREALTIME	lo mismo con microsegundos
//	BASHPID			el PID del proceso: en un subshell, el suyo; las asignaciones no cuentan
//	LINENO			la línea de la orden; asignarla no cambia nada, como en bash
//	HISTCMD			el número de la orden en curso en el historial, 0 sin historial
//	BASH_COMMAND	la orden que se ejecuta (shell.bash_command)
//	BASH_ARGV0		$0; asignarla cambia $0 y el nombre de los mensajes de error, como en bash. Sin
//					leerla antes, += suma al valor vacío, como en bash
//	SHELLOPTS		las opciones de set activadas; de solo lectura. Si llega en el entorno, las activa
//	BASHOPTS		lo mismo con las de shopt
//	DIRSTACK		array con el directorio actual y la pila de pushd; asignar un elemento que ya
//					está en la pila lo cambia, como en bash
//	BASH_ALIASES	asociativo con los alias, y BASH_CMDS, con la tabla hash: se rehacen al leerlos,
//					como en bash (unset de un elemento no quita nada: vuelve al leer), y asignar un
//					elemento crea el alias o la entrada, sin guardarlo en el array
//	GROUPS			array con los grupos del usuario, el real primero. Se llena la primera vez que
//					se lee y no se rehace, aunque se borren sus elementos, como en bash. Asignarla
//					no hace nada (VAR_NOASSIGN)

#pragma region "Inherited"

	static char	*g_inherited[2];		// SHELLOPTS y BASHOPTS del entorno, hasta aplicarlas

#pragma endregion

#pragma region "Variables"

	#define DYNAMIC_SIZE	64

	static long			g_seconds_base;			// lo asignado a SECONDS
	static time_t		g_seconds_start;		// cuándo se asignó, o el arranque
	static uint32_t		g_random_seed = 1;
	static int			g_random_last;
	static pid_t		g_random_pid;			// el proceso que sembró: un subshell siembra de nuevo

#pragma endregion

#pragma region "Random"

	// intrand32 de bash: x = 16807 * x mod (2^31 - 1), sin desbordar
	static uint32_t random_next(uint32_t last) {
		int32_t		h, l, t;
		uint32_t	value = last ? last : 123459876;

		h = (int32_t)(value / 127773);
		l = (int32_t)(value - 127773 * (uint32_t)h);
		t = 16807 * l - 2836 * h;
		if (t < 0) t += 0x7fffffff;
		return ((uint32_t)t);
	}

	static void random_seed(uint32_t seed) {
		g_random_seed = seed;
		g_random_last = 0;
		g_random_pid = getpid();
	}

	// Como seedrand de bash: la hora, el PID y una dirección
	static void random_seed_time(void) {
		struct timeval now;

		gettimeofday(&now, NULL);
		random_seed((uint32_t)(now.tv_sec ^ now.tv_usec ^ getpid() ^ (uintptr_t)&now));
	}

	// get_random_number de bash: dos seguidos nunca son iguales
	static int random_value(void) {
		int value = 0;

		if (g_random_pid != getpid()) random_seed_time();
		do {
			g_random_seed = random_next(g_random_seed);
			value = (int)(((g_random_seed >> 16) ^ (g_random_seed & 65535)) & 0x7fff);
		} while (value == g_random_last);
		g_random_last = value;
		return (value);
	}

#pragma endregion

#pragma region "Value"

	// El tamaño del bloque: SHELLOPTS y BASHOPTS caben con todas sus opciones activadas
	static size_t block_size(const char *key) {
		if (!strcmp(key, "SHELLOPTS"))	return (options_names(O_SET, NULL, 0));
		if (!strcmp(key, "BASHOPTS"))	return (options_names(O_SHOPT, NULL, 0));
		return (DYNAMIC_SIZE);
	}

	// El valor actual de una variable dinámica, escrito en su bloque
	// DIRSTACK: el directorio actual y la pila, del más reciente al fondo, como get_directory_stack
	static void dirstack_refresh(t_var *var) {
		int			count = dirs_length() + 1;
		const char	**values = calloc((size_t)count, sizeof(char *));

		values[0] = "";
		if (shell.dirs.cwd) values[0] = shell.dirs.cwd;
		for (int i = 1; i < count; ++i) values[i] = dirs_get(count - 1 - i);
		variable_array_replace(var, values, count);
		free(values);
	}

	// GROUPS: los de getgroups, con el grupo real en el 0, como get_group_list de bash. Si no
	// está, va delante; si está en otro sitio, se cambia con el que haya en el 0
	static void groups_fill(t_var *var) {
		static int	filled;
		const gid_t	real = getgid();

		if (filled) return;
		filled = 1;
		int		size = getgroups(0, NULL);
		if (size < 0) size = 0;
		gid_t	*groups = calloc((size_t)size + 1, sizeof(gid_t));
		int		count = getgroups(size, groups);
		if (count < 0) count = 0;

		int position = 0;
		while (position < count && groups[position] != real) position++;
		if (position == count) {
			memmove(groups + 1, groups, (size_t)count * sizeof(gid_t));
			count++;
			position = 0;
		}
		groups[position] = groups[0];
		groups[0] = real;

		char		(*numbers)[24] = calloc((size_t)count, sizeof(*numbers));
		const char	**values = calloc((size_t)count, sizeof(char *));
		for (int i = 0; i < count; ++i) {
			snprintf(numbers[i], sizeof(numbers[i]), "%lu", (unsigned long)groups[i]);
			values[i] = numbers[i];
		}
		variable_array_replace(var, values, count);
		free(values);
		free(numbers);
		free(groups);
	}

	// BASH_ALIASES y BASH_CMDS: los nombres y valores de la tabla de alias o de la de hash. bash
	// recorre su tabla, donde cada cubeta tiene primero el más nuevo, y los inserta al principio
	// de las cubetas de la nueva: insertarlos del más nuevo al más antiguo da el mismo orden
	// (mientras su tabla no haya crecido, con más de 128 alias o 512 órdenes)
	typedef struct s_entry {
		const char	*name;
		const char	*value;
		long		order;
	} t_entry;

	static int compare_newest(const void *a, const void *b) {
		const t_entry *first = a;
		const t_entry *second = b;

		return ((first->order < second->order) - (first->order > second->order));
	}

	static void table_refresh(t_var *var) {
		int aliases = !strcmp(var->key, "BASH_ALIASES");
		int count = 0;

		for (int i = 0; i < HASH_SIZE; ++i) {
			if (aliases)	for (t_alias *alias = shell.alias[i]; alias; alias = alias->next) count++;
			else			for (t_hash *hash = shell.hash[i]; hash; hash = hash->next) count++;
		}

		t_entry *entries = calloc((size_t)count + 1, sizeof(t_entry));
		int n = 0;
		for (int i = 0; i < HASH_SIZE; ++i) {
			if (aliases)	for (t_alias *alias = shell.alias[i]; alias; alias = alias->next) entries[n++] = (t_entry){alias->name, alias->value, alias->order};
			else			for (t_hash *hash = shell.hash[i]; hash; hash = hash->next) entries[n++] = (t_entry){hash->name, hash->path, hash->order};
		}
		qsort(entries, (size_t)count, sizeof(t_entry), compare_newest);

		const char **keys = calloc((size_t)count + 1, sizeof(char *));
		const char **values = calloc((size_t)count + 1, sizeof(char *));
		for (int i = 0; i < count; ++i) {
			keys[i] = entries[i].name;
			values[i] = entries[i].value;
			if (!values[i]) values[i] = "";
		}
		// Las cubetas de las tablas de alias y de ficheros de bash
		unsigned int buckets = 256;
		if (aliases) buckets = 64;
		variable_assoc_replace(var, keys, values, count, buckets);
		free(keys);
		free(values);
		free(entries);
	}

	void dynamic_refresh(t_var *var) {
		if (!var || !(var->flags & VAR_DYNAMIC)) return;
		var->flags &= ~VAR_FRESH;
		if (!strcmp(var->key, "SECONDS")) var->flags |= VAR_INTEGER;
		if (!strcmp(var->key, "DIRSTACK") && (var->flags & VAR_ARRAY)) return (dirstack_refresh(var));
		if (!strcmp(var->key, "GROUPS") && (var->flags & VAR_ARRAY)) return (groups_fill(var));
		if ((var->flags & VAR_ASSOCIATIVE) && (!strcmp(var->key, "BASH_ALIASES") || !strcmp(var->key, "BASH_CMDS"))) return (table_refresh(var));
		if (!var->data.scalar) return;
		if (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) return;

		char	*value = var->data.scalar;
		const char *key = var->key;

		if (!strcmp(key, "SECONDS")) {
			snprintf(value, DYNAMIC_SIZE, "%ld", g_seconds_base + (long)(time(NULL) - g_seconds_start));
		} else if (!strcmp(key, "RANDOM")) {
			snprintf(value, DYNAMIC_SIZE, "%d", random_value());
		} else if (!strcmp(key, "SRANDOM")) {
			uint32_t number = 0;
			if (getrandom(&number, sizeof(number), 0) != sizeof(number)) number = (uint32_t)random_value() << 16 ^ (uint32_t)random_value();
			snprintf(value, DYNAMIC_SIZE, "%u", number);
		} else if (!strcmp(key, "BASHPID")) {
			snprintf(value, DYNAMIC_SIZE, "%ld", (long)getpid());
		} else if (!strcmp(key, "LINENO")) {
			snprintf(value, DYNAMIC_SIZE, "%d", shell.lineno);
		} else if (!strcmp(key, "EPOCHSECONDS")) {
			snprintf(value, DYNAMIC_SIZE, "%ld", (long)time(NULL));
		} else if (!strcmp(key, "HISTCMD")) {
			// El número de la orden en curso: si ya ha entrado en el historial, es la última
			long number = 0;
			if (shell.options.history) number = (long)history_histcmd() - (history_entry_last_if_added() != NULL);
			snprintf(value, DYNAMIC_SIZE, "%ld", number);
		} else if (!strcmp(key, "BASH_COMMAND") || !strcmp(key, "BASH_ARGV0")) {
			// El texto cambia de largo: BASH_COMMAND se cambia solo entre orden y orden, nunca a
			// mitad de una expansión, y $0 solo al asignar BASH_ARGV0, que ya cambia el valor
			// guardado, así que liberar el anterior es seguro
			const char *text = shell.bash_command;
			if (!strcmp(key, "BASH_ARGV0")) text = shell.env->argv0;
			if (!text) text = "";
			if (strcmp(value, text)) {
				char *copy = ft_strdup(text);
				if (copy) {
					free(var->data.scalar);
					var->data.scalar = copy;
				}
			}
		} else if (!strcmp(key, "SHELLOPTS")) {
			options_names(O_SET, value, block_size(key));
		} else if (!strcmp(key, "BASHOPTS")) {
			options_names(O_SHOPT, value, block_size(key));
		} else if (!strcmp(key, "EPOCHREALTIME")) {
			struct timeval now;
			gettimeofday(&now, NULL);
			snprintf(value, DYNAMIC_SIZE, "%ld.%06ld", (long)now.tv_sec, (long)now.tv_usec);
		}
	}

	// Cambia el valor guardado por un bloque de tamaño fijo, con el mismo texto
	static int fixed_block(t_var *var) {
		if (!strcmp(var->key, "BASH_COMMAND") || !strcmp(var->key, "BASH_ARGV0")) return (0);

		size_t size = block_size(var->key);
		char *block = calloc(size, 1);
		if (!block) return (1);
		if (var->data.scalar) snprintf(block, size, "%s", var->data.scalar);
		free(var->data.scalar);
		var->data.scalar = block;
		return (0);
	}

	// Después de asignar: SECONDS cuenta desde ahí con lo asignado y RANDOM se siembra. El
	// valor ya viene evaluado, porque son enteras
	// Un número como legal_number de bash: espacios delante y detrás, y nada más. Devuelve 1 si
	// lo es
	static int legal_number(const char *value, long *number) {
		char *end = NULL;

		*number = 0;
		if (!value) return (0);
		errno = 0;
		long parsed = strtol(value, &end, 10);
		if (end == value || errno) return (0);
		while (*end == ' ' || *end == '\t' || *end == '\n') end++;
		if (*end) return (0);
		*number = parsed;
		return (1);
	}

	// Antes de guardar, como las funciones de asignación de bash. BASHPID, EPOCHSECONDS y
	// EPOCHREALTIME no guardan nada, sin evaluar el valor. RANDOM y SECONDS evalúan la expresión
	// por su cuenta: un error se avisa pero no corta la orden, y RANDOM se queda como estaba y
	// SECONDS vuelve a contar desde 0. Devuelve -1 si es una asignación normal, 0 si no hay que
	// guardar nada y 1 si hay que guardar *stored, que hay que liberar
	// BASH_ARGV0: el valor, tal cual (sin -i, -u...), pasa a ser $0 en todos los entornos, también
	// fuera de la función que lo asigna, y el nombre de los mensajes de error de -c y stdin. En
	// modo interactivo, también el del shell (los mensajes y \s del prompt), como shell_name en bash
	static void argv0_assign(const t_var *var, const char *value, int append) {
		char *text = NULL;

		if (append)	text = ft_strjoin((var->data.scalar) ? var->data.scalar : "", (value) ? value : "", J_FREE_NONE);
		else		text = ft_strdup((value) ? value : "");
		if (!text) return;
		for (t_env *env = shell.env; env; env = env->parent) env->argv0 = text;
		shell.message_name = text;
		if (shell.interactive) shell.name = text;
		free(shell.argv0_assigned);
		shell.argv0_assigned = text;
	}

	int dynamic_assign(t_var *var, const char *value, int append, char **stored) {
		*stored = NULL;
		if (!var || !(var->flags & VAR_DYNAMIC) || (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE))) return (-1);

		const char *key = var->key;
		if (!strcmp(key, "BASH_ARGV0")) argv0_assign(var, value, append);
		if (!strcmp(key, "BASHPID") || !strcmp(key, "EPOCHSECONDS") || !strcmp(key, "EPOCHREALTIME")) return (0);
		if (append || (strcmp(key, "RANDOM") && strcmp(key, "SECONDS"))) return (-1);

		long	number = 0;
		int		valid = 0;
		if (var->flags & VAR_INTEGER)	valid = !arith_integer_soft((value) ? value : "", &number);
		else							valid = legal_number(value, &number);
		if (shell.exit || shell.discard) return (0);
		if (!valid && !strcmp(key, "RANDOM")) return (0);
		if (!valid) number = 0;

		char text[32];
		snprintf(text, sizeof(text), "%ld", number);
		*stored = ft_strdup(text);
		return (1);
	}

	void dynamic_assigned(t_var *var) {
		if (!var || !(var->flags & VAR_DYNAMIC)) return;
		var->flags &= ~VAR_FRESH;

		long number = 0;
		legal_number(var->data.scalar, &number);
		if (!strcmp(var->key, "SECONDS")) {
			g_seconds_base = number;
			g_seconds_start = time(NULL);
		}
		if (!strcmp(var->key, "RANDOM")) random_seed((uint32_t)number);
		fixed_block(var);
	}

	// Un elemento de BASH_ALIASES crea el alias, y uno de BASH_CMDS la entrada de la tabla hash,
	// como assign_aliasvar y assign_hashcmd de bash. Con +=, se suma al valor que tiene. Un
	// nombre de alias no válido avisa, y en modo restringido una ruta con / también. Nada de
	// eso es un error de la asignación
	int dynamic_assoc_assign(t_var *var, const char *key, const char *value, int append) {
		int		aliases = !strcmp(var->key, "BASH_ALIASES");
		char	*text = NULL;

		if (aliases && alias_validate(key)) {
			error_print("`%s': invalid alias name", key);
			return (shell.error = 0, 0);
		}
		const char *old = NULL;
		if (append && aliases)	old = alias_get_value(key);
		else if (append)		old = hash_get(key, 1);
		text = ft_strjoin((old) ? old : "", (value) ? value : "", J_FREE_NONE);
		if (!text) return (shell.error = E_NO_MEMORY, 1);

		if (!aliases && shell.restricted && strchr(text, '/'))	error_print("%s: restricted", text);
		else if (aliases)										alias_add(key, text);
		else													hash_add_path(key, text);
		free(text);
		shell.error = 0;
		return (0);
	}

	// Después de asignar un elemento de un array dinámico
	void dynamic_element_assigned(t_var *var, long index, const char *value) {
		if (!strcmp(var->key, "DIRSTACK")) dirs_assign_element(index, value);
	}

	// Cuando vuelve a ser dinámica, al deshacer una asignación temporal (SECONDS=1 cmd): su
	// valor vuelve a un bloque de tamaño fijo, sin contar de nuevo ni sembrar
	void dynamic_restored(t_var *var) {
		if (!var || !(var->flags & VAR_DYNAMIC) || !var->data.scalar) return;
		fixed_block(var);
	}

#pragma endregion

#pragma region "Initialize"

	static void dynamic_add(t_env *env, const char *key, int flags) {
		const char *initial = "0";

		if (!strcmp(key, "BASH_ARGV0")) initial = "";
		if (variable_scalar_set(env, key, initial, 0, flags, 0)) return;

		t_var *var = variable_get(env, key, 0);
		shell.error = 0;
		if (!var || fixed_block(var)) return;
		var->flags |= VAR_DYNAMIC;
		if (strcmp(key, "SHELLOPTS") && strcmp(key, "BASHOPTS")) var->flags |= VAR_FRESH;
	}

	void dynamic_initialize(t_env *env) {
		g_seconds_start = (time_t)shell.started;
		random_seed_time();
		dynamic_add(env, "SECONDS", VAR_NONE);
		dynamic_add(env, "RANDOM", VAR_INTEGER);
		dynamic_add(env, "SRANDOM", VAR_INTEGER);
		dynamic_add(env, "EPOCHSECONDS", VAR_NONE);
		dynamic_add(env, "EPOCHREALTIME", VAR_NONE);
		dynamic_add(env, "BASHPID", VAR_INTEGER);
		dynamic_add(env, "LINENO", VAR_NONE);
		dynamic_add(env, "BASH_COMMAND", VAR_NONE);
		dynamic_add(env, "BASH_ARGV0", VAR_NONE);
		dynamic_add(env, "HISTCMD", VAR_INTEGER);

		// BASH_ALIASES y BASH_CMDS, asociativos vacíos hasta que se leen
		const char *tables[2] = {"BASH_ALIASES", "BASH_CMDS"};
		for (int i = 0; i < 2; ++i) {
			if (variable_scalar_set(env, tables[i], NULL, 0, VAR_NONE, 0) || variable_array_convert(env, tables[i], 1)) continue;
			t_var *var = variable_get_stored(env, tables[i], 0);
			if (var) var->flags = (var->flags & ~VAR_UNASSIGNED) | VAR_DYNAMIC;
		}

		// DIRSTACK y GROUPS son arrays, vacíos hasta que se leen, como en bash (set los muestra así)
		const char *arrays[2] = {"DIRSTACK", "GROUPS"};
		for (int i = 0; i < 2; ++i) {
			if (variable_array_set(env, arrays[i], 0, "", 0, 0) || variable_array_remove(env, arrays[i], 0)) continue;
			t_var *var = variable_get_stored(env, arrays[i], 0);
			if (var) var->flags |= VAR_DYNAMIC;
			if (var && i) var->flags |= VAR_NOASSIGN;
		}
		shell.error = 0;

		// SHELLOPTS y BASHOPTS del entorno activan sus opciones después de las de la línea de
		// órdenes (dynamic_import_options), como en bash, y siguen exportadas
		const char *names[2] = {"SHELLOPTS", "BASHOPTS"};
		for (int i = 0; i < 2; ++i) {
			const char *inherited = variable_scalar_get(env, names[i]);
			free(g_inherited[i]);
			g_inherited[i] = (inherited) ? ft_strdup(inherited) : NULL;
			dynamic_add(env, names[i], VAR_READONLY);
		}
		shell.error = 0;
	}

	// Las opciones de SHELLOPTS y BASHOPTS del entorno, salvo en modo privilegiado
	void dynamic_import_options(int privileged) {
		const int types[2] = {O_SET, O_SHOPT};

		for (int i = 0; i < 2; ++i) {
			if (g_inherited[i] && !privileged) options_from_names(types[i], g_inherited[i]);
			free(g_inherited[i]);
			g_inherited[i] = NULL;
		}
	}

#pragma endregion
