#pragma region "Includes"

	#include "executor/executor.h"
	#include "executor/function.h"
	#include "parser/parser.h"
	#include "terminal/input.h"
	#include "internal/shell.h"
	#include "internal/trap.h"
	#include "utils/utils.h"

	#include <ctype.h>
	#include <limits.h>
	#include <stdio.h>
	#include <string.h>
	#include <sys/resource.h>

#pragma endregion

#pragma region "Table"

	#pragma region "Hash"

		static unsigned int function_hash(const char *name) {
			unsigned int hash = 5381;

			while (*name) hash = hash * 33 + (unsigned char)*name++;
			return (hash % HASH_SIZE);
		}

	#pragma endregion

	#pragma region "Free"

		static void function_free(t_function *function) {
			if (!function) return;

			free(function->name);
			free(function->source);
			node_free(function->body);
			free(function);
		}

		// Sale de la tabla. Si alguna llamada la está ejecutando, la libera la última al terminar
		static void function_detach(t_function *function) {
			function->removed = 1;
			function->next = NULL;
			if (!function->calls) function_free(function);
		}

	#pragma endregion

	#pragma region "Find"

		t_function *function_find(const char *name) {
			if (!name) return (NULL);

			for (t_function *function = shell.function[function_hash(name)]; function; function = function->next)
				if (!strcmp(function->name, name)) return (function);
			return (NULL);
		}

	#pragma endregion

	#pragma region "Unset"

		// Devuelve 1 si no existía
		int function_unset(const char *name) {
			t_function **link = &shell.function[function_hash(name)];

			for (; *link; link = &(*link)->next) {
				t_function *function = *link;
				if (strcmp(function->name, name)) continue;
				*link = function->next;
				function_detach(function);
				return (0);
			}
			return (1);
		}

	#pragma endregion

	#pragma region "Define"

		// El cuerpo es el compuesto de la definición, con sus redirecciones. Una redefinición
		// conserva export -f, como en bash. line es la del nombre (declare -F con extdebug)
		int function_define(const char *name, const t_node *body, int line) {
			t_function *old = function_find(name);
			if (old && old->readonly) {
				error_print("%s: readonly function", name);
				return (1);
			}

			t_function *function = calloc(1, sizeof(t_function));
			if (!function) {
				error_print("%s: cannot allocate memory", name);
				return (1);
			}

			function->name = ft_strdup(name);
			function->source = ft_strdup(parser_source_name());
			function->body = node_clone(body);
			function->line = line;
			if (!function->name || !function->source) {
				function_free(function);
				error_print("%s: cannot allocate memory", name);
				return (1);
			}

			if (old) {
				function->exported = old->exported;
				function_unset(name);
			}

			unsigned int hash = function_hash(name);
			function->next = shell.function[hash];
			shell.function[hash] = function;
			return (0);
		}

	#pragma endregion

	#pragma region "Sorted"

		// Todas las funciones por orden alfabético, para declare -f y -F. El array es de quien llama
		t_function **functions_sorted(int *count) {
			int total = 0;

			for (int i = 0; i < HASH_SIZE; ++i)
				for (t_function *function = shell.function[i]; function; function = function->next) total++;

			t_function **array = calloc(total + 1, sizeof(t_function *));
			if (!array) return (*count = 0, NULL);

			int n = 0;
			for (int i = 0; i < HASH_SIZE; ++i)
				for (t_function *function = shell.function[i]; function; function = function->next) array[n++] = function;

			// Inserción: suele haber pocas
			for (int i = 1; i < n; ++i) {
				t_function *current = array[i];
				int j = i - 1;
				for (; j >= 0 && strcmp(array[j]->name, current->name) > 0; --j) array[j + 1] = array[j];
				array[j + 1] = current;
			}

			*count = n;
			return (array);
		}

	#pragma endregion

	#pragma region "Print"

		// Los atributos como los escribe declare: -f, -fr (readonly -f), -fx (export -f) o -frx
		const char *function_flags(const t_function *function) {
			if (function->readonly && function->exported)	return ("-frx");
			if (function->readonly)							return ("-fr");
			if (function->exported)							return ("-fx");
			return ("-f");
		}

		// Como show_var_attributes de bash: la definición y, si tiene atributos, la línea de
		// declare que los repone. Sin la definición (-F), solo la línea de declare
		void function_print(const t_function *function, int definition) {
			if (definition) {
				char *text = function_text(function->name, function->body);
				printf("%s\n", (text) ? text : "");
				free(text);
				if (!function->readonly && !function->exported) return;
			}

			printf("declare %s %s\n", function_flags(function), function->name);
		}

	#pragma endregion

	#pragma region "Clear"

		void functions_clear(void) {
			for (int i = 0; i < HASH_SIZE; ++i) {
				t_function *function = shell.function[i];
				shell.function[i] = NULL;
				while (function) {
					t_function *next = function->next;
					function_detach(function);
					function = next;
				}
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "Environment"

	#define EXPORT_PREFIX	"BASH_FUNC_"
	#define EXPORT_SUFFIX	"%%"

	#pragma region "Export"

		// export -f: cada función exportada va al entorno de los hijos como BASH_FUNC_nombre%%,
		// con el formato de bash, así un bash hijo también la recibe. Se añaden al final del
		// array, que se agranda. Devuelve el array, o NULL sin memoria (y lo libera)
		char **functions_environment(char **envp) {
			if (!envp) return (NULL);

			int count = 0;
			while (envp[count]) count++;

			for (int i = 0; i < HASH_SIZE; ++i) {
				for (t_function *function = shell.function[i]; function; function = function->next) {
					if (!function->exported) continue;

					char *text = function_export_text(function->body);
					char *entry = ft_strjoin_sep(EXPORT_PREFIX, function->name, EXPORT_SUFFIX "=", J_FREE_NONE);
					if (entry) entry = ft_strjoin(entry, text, J_FREE_VAL_1);
					free(text);

					char **grown = realloc(envp, (count + 2) * sizeof(char *));
					if (!entry || !grown) {
						free(entry);
						array_free((grown) ? grown : envp);
						return (NULL);
					}
					envp = grown;
					envp[count++] = entry;
					envp[count] = NULL;
				}
			}
			return (envp);
		}

	#pragma endregion

	#pragma region "Import"

		// Una sola definición con ese nombre, como bash desde shellshock: si el texto trae algo
		// más que la función, no se importa y no se ejecuta nada
		static void function_import(const char *name, const char *value) {
			char prefix[4096];
			snprintf(prefix, sizeof(prefix), "%s: %s", shell.name, name);

			char *text = ft_strjoin_sep(name, " ", value, J_FREE_NONE);
			if (!text) return;
			// Como bash, las líneas de una función importada empiezan en 0: la primera no tiene número
			t_node *node = parse_first_command(text, prefix, 0);
			free(text);

			t_node *definition = node;
			while (definition && definition->type == NODE_LIST && !definition->redirs && definition->list.items
				&& !definition->list.items->next && !definition->list.items->background)
				definition = definition->list.items->node;

			int valid = (definition && definition->type == NODE_FUNCTION && !strcmp(definition->function.name, name));
			if (definition && !valid) dprintf(STDERR_FILENO, "%s: warning: %s: ignoring function definition attempt\n", shell.name, name);
			if (!valid) {
				dprintf(STDERR_FILENO, "%s: error importing function definition for `%s'\n", shell.name, name);
				node_free(node);
				return;
			}

			function_define(name, definition->function.body, definition->line);
			node_free(node);

			t_function *function = function_find(name);
			if (!function) return;
			function->exported = 1;
			char *source = ft_strdup("environment");
			if (source) {
				free(function->source);
				function->source = source;
			}
		}

		// Al arrancar: BASH_FUNC_nombre%%=() { ... } en el entorno
		// En modo privilegiado no se importa ninguna, como en bash. Las que no se importan, y las
		// que no son una función, pasan tal cual al entorno de los hijos
		void functions_import(const char **envp, int privileged) {
			const size_t	prefix_len = strlen(EXPORT_PREFIX);
			const char		*name_chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_";

			for (int i = 0; envp && envp[i]; ++i) {
				if (strncmp(envp[i], EXPORT_PREFIX, prefix_len)) continue;

				// Con un nombre de variable válido delante del =, es una variable más
				const char *equals = strchr(envp[i], '=');
				if (!equals || strspn(envp[i], name_chars) >= (size_t)(equals - envp[i])) continue;

				const char	*name = envp[i] + prefix_len;
				size_t		suffix_len = strlen(EXPORT_SUFFIX);
				int			function = (equals - name > (long)suffix_len && !strncmp(equals - suffix_len, EXPORT_SUFFIX, suffix_len));
				if (!function || privileged || strncmp(equals + 1, "() {", 4)) {
					variable_invalid_add(envp[i]);
					continue;
				}

				char *function_name = ft_strndup(name, equals - suffix_len - name);
				if (!function_name) continue;
				if (!strchr(function_name, '/')) function_import(function_name, equals + 1);
				free(function_name);
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "Call"

	#pragma region "Nest Limit"

		// FUNCNEST, si es un número positivo, o 0 sin límite: el tope de verdad es la guarda de pila
		int function_nest_limit(void) {
			const char *value = variable_scalar_get(shell.env, "FUNCNEST");
			if (!value || !*value) return (0);

			long limit = 0;
			for (const char *c = value; *c; ++c) {
				if (!isdigit((unsigned char)*c)) return (0);
				limit = limit * 10 + (*c - '0');
				if (limit > INT_MAX) return (0);
			}
			return ((int)limit);
		}

	#pragma endregion

	#pragma region "Stack Guard"

		// Además del tope de llamadas, la pila de verdad: una función, un eval o un . anidados
		// gastan pila de C distinta según su cuerpo (un . con su parser gasta unas diez veces
		// más que una llamada simple), y bash se cae con SIGSEGV. Si ya se han gastado tres
		// cuartos del límite de la pila (8 MiB si no tiene), no se anida más
		static size_t stack_budget(void) {
			static size_t budget;

			if (!budget) {
				struct rlimit	limit;
				size_t			size = 8 * 1024 * 1024;

				if (!getrlimit(RLIMIT_STACK, &limit) && limit.rlim_cur != RLIM_INFINITY && limit.rlim_cur < size) size = limit.rlim_cur;
				budget = size / 4 * 3;
			}
			return (budget);
		}

		// La pila que queda hasta el límite de la guarda, para lo que recorre por recursión
		// código que no es del shell, como regcomp
		size_t executor_stack_left(void) {
			const char	*here = __builtin_frame_address(0);
			size_t		budget = stack_budget();

			if (!shell.stack_base || here > shell.stack_base) return (budget);
			size_t used = (size_t)(shell.stack_base - here);
			if (used >= budget) return (0);
			return (budget - used);
		}

		static unsigned g_stack_trips;

		int executor_stack_exhausted(void) {
			if (executor_stack_left()) return (0);
			g_stack_trips++;
			return (1);
		}

		// Cuántas veces ha saltado la guarda: quien recursa por un camino que absorbe los errores
		// (${x@P}) sabe así si lo que ha fallado debajo era la pila
		unsigned executor_stack_trips(void) {
			return (g_stack_trips);
		}

	#pragma endregion

	#pragma region "Traps"

		static const int g_hidden_traps[CALL_HIDDEN_TRAPS] = {TRAP_DEBUG, TRAP_RETURN, TRAP_ERR};

		// Como bash, una función no ve DEBUG ni RETURN sin set -T, ni ERR sin set -E. Al volver
		// se restauran, salvo que la función haya puesto otra
		static void traps_hide(t_call *call) {
			for (int i = 0; i < CALL_HIDDEN_TRAPS; ++i) {
				int index = g_hidden_traps[i];
				int inherit = shell.options.functrace;
				if (index == TRAP_ERR) inherit = shell.options.errtrace;
				if (!inherit) call->hidden[i] = trap_take(index);
			}
		}

		static void traps_unhide(t_call *call) {
			for (int i = 0; i < CALL_HIDDEN_TRAPS; ++i) {
				trap_give(g_hidden_traps[i], call->hidden[i]);
				call->hidden[i] = NULL;
			}
		}

	#pragma endregion

	#pragma region "Options"

		// local -: las opciones de set (no las de shopt) vuelven a como estaban al terminar la
		// función, como en bash. Una segunda vez no cambia lo guardado
		int function_save_options(void) {
			// La función más cercana, saltando los . de dentro
			t_call *call = shell.call;
			while (call && !call->function) call = call->outer;
			if (!call) return (1);
			if (call->saved_options) return (0);

			int count = 0;
			int type = 0;
			while (option_name(count, &type)) count++;

			call->saved_options = calloc(count + 1, sizeof(int));
			if (!call->saved_options) return (1);
			for (int i = 0; i < count; ++i) {
				const char *name = option_name(i, &type);
				call->saved_options[i] = (type == O_SET) ? option_get(name) : -1;
			}
			return (0);
		}

		static void options_restore(t_call *call) {
			if (!call->saved_options) return;

			int type = 0;
			for (int i = 0; option_name(i, &type); ++i) {
				const char *name = option_name(i, &type);
				int saved = call->saved_options[i];
				if (type == O_SET && saved >= 0 && option_get(name) != saved) option_set(name, saved, O_SET);
			}
			free(call->saved_options);
			call->saved_options = NULL;
		}

	#pragma endregion

	#pragma region "End"

		// Deshace la llamada: el entorno de la función, los bucles y las trampas de quien llamó.
		// También desde la pila de limpieza, si un hijo sale en mitad de la función
		static void call_end(t_call *call) {
			t_env *env = call->env;

			if (shell.env == env) shell.env = env->parent;
			specials_restore(env);
			positional_params_clear(env);
			variable_clear_table(env->variable);
			free(env);
			call->env = NULL;

			shell.call = call->outer;
			shell.call_depth--;
			shell.loop_level = call->loop_level;
			traps_unhide(call);
			options_restore(call);

			t_function *function = call->function;
			function->calls--;
			if (function->removed && !function->calls) function_free(function);
		}

		static void call_release(void *data) {
			call_end(data);
		}

	#pragma endregion

	#pragma region "Begin"

		// Un entorno nuevo con los parámetros posicionales. $0 no cambia
		static t_env *call_env(int argc, char **argv) {
			t_env *env = calloc(1, sizeof(t_env));
			if (!env) return (NULL);

			env->sourced = SRC_FUNCTION;
			variable_env_link(env, shell.env);
			env->argv0 = shell.env->argv0;
			if (positional_params_set(env, argc - 1, argv + 1)) {
				free(env);
				return (NULL);
			}
			return (env);
		}

	#pragma endregion

	// Ejecuta la función con argv como parámetros posicionales. Pasar de FUNCNEST, o quedarse sin
	// pila (bash se caería), descarta la orden en curso, en el nivel más cercano (eval, . o la entrada), como el
	// jump_to_top_level (DISCARD) de bash. Devuelve el código de salida
	int function_call(t_function *function, int argc, char **argv) {
		int limit = function_nest_limit();
		int over_limit = (limit > 0 && shell.call_depth >= limit);
		if (over_limit || executor_stack_exhausted()) {
			if (!over_limit) limit = shell.call_depth;
			error_print("%s: maximum function nesting level exceeded (%d)", argv[0], limit);
			shell.discard = DISCARD_COMMAND;
			return (1);
		}

		t_call call;
		memset(&call, 0, sizeof(t_call));
		call.env = call_env(argc, argv);
		if (!call.env) {
			error_print("%s: cannot allocate memory", argv[0]);
			return (1);
		}

		// Con extdebug, los argumentos van a BASH_ARGV y BASH_ARGC, como en bash. Antes, si no
		// lo estaban ya, las dos se llenan con los parámetros posicionales de quien llama
		if (shell.options.extdebug) {
			function_args_init();
			call.args = argv + 1;
			call.args_count = argc - 1;
		}

		call.function = function;
		call.parser = parser_active();
		call.line = shell.lineno;
		call.loop_level = shell.loop_level;
		call.outer = shell.call;
		function->calls++;
		traps_hide(&call);

		shell.env = call.env;
		shell.call = &call;
		shell.call_depth++;
		shell.loop_level = 0;
		cleanup_push(&call.cleanup, call_release, &call);

		// Con set -T, la trampa DEBUG también salta al entrar, como en bash. Si extdebug salta
		// el cuerpo, la función devuelve el código de la trampa sin la trampa RETURN; con 2,
		// vuelve con 2 (bash se queda colgado)
		int skip = trap_run_debug();
		if (!skip) execute(function->body);
		else if (!shell.returning) shell.exit_code = skip;

		// return termina aquí. La trampa RETURN va antes de salir de la función, con su $?
		shell.returning = 0;
		int exit_code = shell.exit_code;
		if (!skip && !executor_stopped()) trap_run_return();
		shell.exit_code = exit_code;

		cleanup_pop(&call.cleanup);
		call_end(&call);
		return (exit_code);
	}

	#pragma region "Messages"

		// Los errores dentro de una función llevan el fichero donde se definió, mientras no se
		// haya empezado a leer otro (un . dentro de la función)
		// Dentro de un ., los mensajes son del fichero, que es el parser activo
		const void *function_call_parser(void) {
			if (!shell.call || !shell.call->function) return (NULL);
			return (shell.call->parser);
		}

		const char *function_call_source(void) {
			if (!shell.call || !shell.call->function) return (NULL);
			return (shell.call->function->source);
		}

	#pragma endregion

	#pragma region "Source"

		// . y source van a la pila como en bash: FUNCNAME dice "source", BASH_SOURCE el fichero y
		// BASH_LINENO la línea del .. No cuentan para FUNCNEST ni crean un entorno
		void function_source_push(t_call *call, const char *path) {
			memset(call, 0, sizeof(t_call));
			call->source = path;
			call->line = shell.lineno;
			call->outer = shell.call;
			shell.call = call;
		}

		void function_source_pop(t_call *call) {
			shell.call = call->outer;
		}



	#pragma endregion

#pragma endregion

#pragma region "Stack"

	// FUNCNAME, BASH_SOURCE y BASH_LINENO se calculan al leerlos, con la pila de llamadas: el 0
	// es la llamada más interna. En un script, al fondo están main, el script y 0, como en bash.
	// Fuera de una función, FUNCNAME no existe y los otros dos solo tienen el fondo

	static int script_bottom(void) {
		return (shell.mode == MD_FILE && shell.startup.script);
	}

	#pragma region "Arguments"

		// BASH_ARGV y BASH_ARGC, como en bash: cada llamada que añade algo (una función o un
		// . con argumentos, con extdebug; un . sin ellos, siempre su fichero) pone sus argumentos
		// del último al primero en BASH_ARGV y cuántos son en BASH_ARGC. Al fondo, desde la
		// primera vez que hace falta, los parámetros posicionales de ese momento: al activar
		// extdebug, al llamar con ella, o al leer una de las dos fuera de una función sin ella.
		// Son de solo lectura y no cambian con set ni con shift
		static char	**g_args_base;
		static int	g_args_base_count;
		static int	g_args_initialized;
		static int	g_args_listing;			// el listado de declare y set no las llena, como en bash

		void function_args_init(void) {
			if (g_args_initialized) return;

			g_args_base = array_clone(shell.env->argc, (const char **)shell.env->argv);
			g_args_base_count = (g_args_base) ? shell.env->argc : 0;
			g_args_initialized = 1;
		}

		void function_args_clear(void) {
			array_free(g_args_base);
			g_args_base = NULL;
			g_args_base_count = 0;
			g_args_initialized = 0;
		}

		static int args_count(const char *key) {
			if (!shell.call_depth && !shell.options.extdebug && !g_args_listing) function_args_init();

			int count = (g_args_initialized) ? 1 : 0;
			if (!strcmp(key, "BASH_ARGV")) count = g_args_base_count;
			for (const t_call *call = shell.call; call; call = call->outer) {
				if (!call->args) continue;
				count += (!strcmp(key, "BASH_ARGV")) ? call->args_count : 1;
			}
			return (count);
		}

		static char *args_get(const char *key, int index) {
			static char number[32];
			int argv = !strcmp(key, "BASH_ARGV");

			for (const t_call *call = shell.call; call; call = call->outer) {
				if (!call->args) continue;
				if (!argv && !index) {
					snprintf(number, sizeof(number), "%d", call->args_count);
					return (number);
				}
				if (!argv) {
					index--;
					continue;
				}
				if (index < call->args_count) return (call->args[call->args_count - 1 - index]);
				index -= call->args_count;
			}
			if (!argv) {
				snprintf(number, sizeof(number), "%d", g_args_base_count);
				return (number);
			}
			if (index < g_args_base_count) return (g_args_base[g_args_base_count - 1 - index]);
			return (NULL);
		}

	#pragma endregion

	// Las llamadas en la pila: funciones y .
	static int stack_frames(void) {
		int frames = 0;
		for (const t_call *call = shell.call; call; call = call->outer) frames++;
		return (frames);
	}

	#pragma region "Variables"

		// Como las variables noassign y nounset de bash: asignarlas no hace nada, declare y local
		// no pueden darles valor ni hacerlas locales y unset no las borra. FUNCNAME sí se puede
		// borrar, y desde entonces es una variable normal, también dentro de las funciones
		// Como en bash, guardan los atributos que les pone declare, export o readonly: salen en
		// el listado, y con readonly asignarlas es un error
		static const char	*g_stack_names[] = {"FUNCNAME", "BASH_SOURCE", "BASH_LINENO", "BASH_ARGV", "BASH_ARGC", NULL};
		static int			g_stack_flags[5];
		static int			g_funcname_unset;

		static int stack_index(const char *key) {
			for (int i = 0; key && g_stack_names[i]; ++i)
				if (!strcmp(key, g_stack_names[i])) return ((i || !g_funcname_unset) ? i : -1);
			return (-1);
		}

		int function_stack_variable(const char *key) {
			return (stack_index(key) >= 0);
		}

		int function_stack_flags(const char *key) {
			int index = stack_index(key);
			return ((index < 0) ? 0 : g_stack_flags[index]);
		}

		void function_stack_set_flags(const char *key, int set, int unset) {
			int index = stack_index(key);
			if (index < 0) return;
			g_stack_flags[index] |= set;
			g_stack_flags[index] &= ~unset;
		}

		// unset de una de ellas: 0 si se ha borrado (FUNCNAME) y 1 si no se puede
		int function_stack_unset(const char *key) {
			if (strcmp(key, "FUNCNAME")) return (1);
			g_funcname_unset = 1;
			g_stack_flags[0] = 0;
			return (0);
		}

	#pragma endregion

	int function_stack_count(const char *key) {
		int bottom = script_bottom();

		if (!strcmp(key, "FUNCNAME")) {
			if (g_funcname_unset) return (-1);
			if (!shell.call_depth) return (0);
			return (stack_frames() + bottom);
		}
		if (!strcmp(key, "BASH_SOURCE") || !strcmp(key, "BASH_LINENO")) return (stack_frames() + bottom);
		if (!strcmp(key, "BASH_ARGV") || !strcmp(key, "BASH_ARGC")) return (args_count(key));
		return (-1);
	}

	char *function_stack_get(const char *key, int index) {
		static char number[32];
		int count = function_stack_count(key);

		if (count < 0 || index < 0 || index >= count) return (NULL);
		if (!strcmp(key, "BASH_ARGV") || !strcmp(key, "BASH_ARGC")) return (args_get(key, index));

		const t_call *call = shell.call;
		for (int i = 0; i < index && call; ++i) call = call->outer;

		if (!strcmp(key, "FUNCNAME")) {
			if (!call) return ("main");
			if (!call->function) return ("source");
			return (call->function->name);
		}
		if (!strcmp(key, "BASH_SOURCE")) {
			if (!call) return ((char *)shell.startup.script);
			if (!call->function) return ((char *)call->source);
			return (call->function->source);
		}

		snprintf(number, sizeof(number), "%d", (call) ? call->line : 0);
		return (number);
	}

	// declare -p de FUNCNAME, BASH_SOURCE o BASH_LINENO, como arrays: fuera de una función,
	// FUNCNAME queda declarada sin elementos y las otras dos vacías, como en bash. NULL si no es
	// una de ellas
	char *function_stack_declaration(const char *key) {
		int count = function_stack_count(key);
		if (count < 0) return (NULL);

		t_var	attributes = { .flags = VAR_ARRAY | function_stack_flags(key) };
		char	letters[16];
		variable_attribute_letters(&attributes, letters);
		char *text = ft_strjoin_sep("declare -", letters, " ", J_FREE_NONE);
		text = ft_strjoin(text, key, J_FREE_VAL_1);
		if (!text || (!count && !strcmp(key, "FUNCNAME"))) return (text);

		text = ft_strjoin(text, "=(", J_FREE_VAL_1);
		for (int i = 0; i < count && text; ++i) {
			char *value = format_for_shell(function_stack_get(key, i));
			char index[32];
			snprintf(index, sizeof(index), "%s[%d]=", (i) ? " " : "", i);
			text = ft_strjoin_sep(text, index, value, J_FREE_VAL_1_3);
		}
		if (text) text = ft_strjoin(text, ")", J_FREE_VAL_1);
		return (text);
	}

	// La línea de una de ellas en el listado de declare (reuse) o de set, o NULL si no sale:
	// FUNCNAME sin elementos no tiene valor y set no la muestra. type son los atributos que
	// tiene que tener (declare -a, -x, readonly...)
	char *function_stack_listing(const char *key, int reuse, int type) {
		if (!function_stack_variable(key)) return (NULL);
		if (((VAR_ARRAY | function_stack_flags(key)) & type) != type) return (NULL);

		g_args_listing = 1;
		int		count = function_stack_count(key);
		char	*text = function_stack_declaration(key);
		g_args_listing = 0;
		if (!text || reuse) return (text);
		if (!count && !strcmp(key, "FUNCNAME")) return (free(text), NULL);

		char *plain = ft_strdup(strchr(text + strlen("declare "), ' ') + 1);
		free(text);
		return (plain);
	}

#pragma endregion
