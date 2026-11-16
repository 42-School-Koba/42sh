#pragma region "Includes"

	#include "expansion/expansion.h"
	#include "executor/executor.h"
	#include "executor/function.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <ctype.h>
	#include <limits.h>
	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>
	#include <wchar.h>

#pragma endregion

// Expansión de parámetros: $nombre, $1, los especiales y ${...} con todos sus formatos. El texto
// de ${...} llega tal cual se escribió y aquí se separa en nombre, índice y operador

#pragma region "Structures"

	// ${...} separado en sus partes
	typedef struct s_brace {
		char		*name;				// nombre, número o especial
		char		*subscript;			// lo que va entre [ ], o NULL
		const char	*op;				// el operador y su palabra, o "" si no hay
		int			length;				// ${#x}
		int			indirect;			// ${!x}
		int			keys;				// ${!a[@]}
		char		prefix;				// ${!prefijo*} y ${!prefijo@}: '*' o '@', o 0
	} t_brace;

#pragma endregion

#pragma region "Value"

	#pragma region "Free"

		void value_free(t_value *value) {
			for (int i = 0; i < value->count; ++i) free(value->items[i]);
			free(value->items);
			memset(value, 0, sizeof(t_value));
		}

	#pragma endregion

	#pragma region "Add"

		// El espacio crece al doble: "$@" con miles de parámetros no puede copiar la lista cada vez
		void value_add(t_value *value, const char *item) {
			if (value->count >= value->capacity) {
				int		capacity = value->capacity * 2;
				if (capacity < 8) capacity = 8;
				char	**items = lex_alloc((capacity + 1) * sizeof(char *));

				for (int i = 0; i < value->count; ++i) items[i] = value->items[i];
				free(value->items);
				value->items = items;
				value->capacity = capacity;
			}
			value->items[value->count++] = lex_strdup(item);
			value->items[value->count] = NULL;
			value->set = 1;
		}

	#pragma endregion

	#pragma region "Join"

		// Los elementos unidos: con star, con el primer carácter de IFS (nada si IFS está vacía y
		// un espacio si no está definida); si no, con un espacio
		char *value_join(const t_value *value, int star) {
			t_text		out = {0};
			const char	*ifs = variable_scalar_get(shell.env, "IFS");
			char		separator = ' ';

			if (star && ifs) separator = ifs[0];
			for (int i = 0; i < value->count; ++i) {
				if (i && separator) text_append_char(&out, separator);
				text_append(&out, value->items[i], strlen(value->items[i]));
			}

			return (text_take(&out));
		}

	#pragma endregion

#pragma endregion

#pragma region "Arrays"

	#pragma region "Values"

		// Los valores (o las claves, con keys) de un array, o el valor de un escalar como único elemento
		void parameter_array_values(const char *name, t_value *value, int keys) {
			int stack = function_stack_count(name);
			if (stack >= 0) {
				for (int i = 0; i < stack; ++i) {
					char number[32];
					snprintf(number, sizeof(number), "%d", i);
					value_add(value, (keys) ? number : function_stack_get(name, i));
				}
				return;
			}

			t_var *var = variable_get(shell.env, name, 1);
			if (!var) return;

			if (!(var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE))) {
				if (var->data.scalar) value_add(value, (keys) ? "0" : var->data.scalar);
				return;
			}

			t_var **elements = NULL;
			int count = variable_elements(var, &elements);
			for (int i = 0; i < count; ++i) value_add(value, (keys) ? elements[i]->key : elements[i]->data.scalar);
			free(elements);
		}

	#pragma endregion

	#pragma region "Element"

		// a[índice]: en un indexado, el índice es aritmético y negativo cuenta desde el final; en un
		// asociativo es una cadena. Devuelve -1 con el error avisado
		static int array_element(const char *name, const char *subscript, t_value *value) {
			char *key = expand_text(subscript, strlen(subscript), SEGMENT_WORD, 1);
			if (!key) return (-1);

			t_var *var = variable_get(shell.env, name, 1);
			if (var && (var->flags & VAR_ASSOCIATIVE)) {
				const char *item = variable_assoc_get(shell.env, name, key);
				if (item) value_add(value, item);
				free(key);
				return (0);
			}

			// El índice puede asignar variables (a[i++]): la variable se busca otra vez después
			long index = 0;
			t_cleanup cleanup;
			expansion_hold(&cleanup, release_string, &key);
			int failed = arith_evaluate(key, NULL, &index);
			cleanup_pop(&cleanup);
			free(key);
			if (failed) {
				arith_abandon();
				return (-1);
			}
			var = variable_get(shell.env, name, 1);
			shell.error = 0;

			// Las de la pila (FUNCNAME, BASH_ARGV...) también cuentan desde el final
			int stack = function_stack_count(name);
			if (stack >= 0) {
				if (index < 0) index = index_add(index, stack);
				if (index < 0) {
					error_print("%s: bad array subscript", name);
					shell.exit_code = 1;
					return (0);
				}
				const char *item = (index > INT_MAX) ? NULL : function_stack_get(name, (int)index);
				if (item) value_add(value, item);
				return (0);
			}
			if (!var) return (0);

			if (!(var->flags & VAR_ARRAY)) {
				if ((index == 0 || index == -1) && var->data.scalar) value_add(value, var->data.scalar);
				return (0);
			}

			if (index < 0) {
				index = index_add(index, index_add(variable_array_max_index(var), 1));
				// Como bash, avisa y sigue con un valor vacío, y $? queda a 1
				if (index < 0) {
					error_print("%s: bad array subscript", name);
					shell.exit_code = 1;
					return (0);
				}
			}
			const char *item = variable_array_get(shell.env, name, index);
			if (item) value_add(value, item);
			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Specials"

	#pragma region "Flags"

		// $-: las opciones de una letra activas, en el orden de bash, y c o s según la entrada
		static void special_flags(t_value *value) {
			const char	*letters = "abefhikmnprtuvxBCEHPT";
			char		flags[32];
			size_t		len = 0;

			for (size_t i = 0; letters[i]; ++i) {
				int active = option_get_char(letters[i]) > 0;
				if (letters[i] == 'i') active = (shell.interactive);
				if (letters[i] == 'r') active = shell.restricted;
				if (active) flags[len++] = letters[i];
			}
			if (shell.mode == MD_ARGUMENT)	flags[len++] = 'c';
			if (shell.mode == MD_STDIN || shell.mode == MD_INTERACTIVE) flags[len++] = 's';
			flags[len] = '\0';
			value_add(value, flags);
		}

	#pragma endregion

	#pragma region "Positional"

		static void special_positional(const char *name, t_value *value) {
			if (name[0] == '@' || name[0] == '*') {
				for (int i = 0; i < shell.env->argc; ++i) value_add(value, shell.env->argv[i]);
				value->list = 1;
				value->star = (name[0] == '*');
				value->set = (shell.env->argc > 0);
				return;
			}

			long position = atol(name);
			if (strlen(name) > 9) return;
			if (position == 0) {
				if (shell.env->argv0) value_add(value, shell.env->argv0);
			}
			else if (position <= shell.env->argc) value_add(value, shell.env->argv[position - 1]);
		}

	#pragma endregion

	#pragma region "Special"

		// Devuelve 1 si name es un parámetro especial o posicional, con su valor en value
		static int special_value(const char *name, t_value *value) {
			char number[32];

			if (isdigit((unsigned char)name[0]) || !strcmp(name, "@") || !strcmp(name, "*")) {
				special_positional(name, value);
				return (1);
			}
			if (name[1]) return (0);

			switch (name[0]) {
				case '?':	snprintf(number, sizeof(number), "%d", shell.exit_code);		break;
				case '$':	snprintf(number, sizeof(number), "%d", shell.pid);				break;
				case '#':	snprintf(number, sizeof(number), "%d", shell.env->argc);		break;
				case '-':	special_flags(value);											return (1);
				case '!':
					if (!shell.last_background) return (1);
					snprintf(number, sizeof(number), "%d", shell.last_background);
					break;
				default:	return (0);
			}

			value_add(value, number);
			return (1);
		}

	#pragma endregion

#pragma endregion

#pragma region "Get"

	// El valor de nombre[índice]. Devuelve -1 si el índice da error
	static int value_get(const char *name, const char *subscript, t_value *value) {
		if (special_value(name, value)) return (0);

		if (subscript && (!strcmp(subscript, "@") || !strcmp(subscript, "*"))) {
			parameter_array_values(name, value, 0);
			value->list = 1;
			value->star = (subscript[0] == '*');
			return (0);
		}
		if (subscript) return (array_element(name, subscript, value));

		// Una referencia a un elemento (declare -n r='a[1]') da el elemento
		char *base = NULL, *element = NULL;
		if (variable_reference_element(shell.env, name, &base, &element)) {
			int failed = value_get(base, element, value);
			free(base);
			free(element);
			return (failed);
		}

		t_var *var = variable_get(shell.env, name, 1);
		if (!var) return (0);

		const char *item = var->data.scalar;
		if (var->flags & VAR_ARRAY)				item = variable_array_get(shell.env, name, 0);
		else if (var->flags & VAR_ASSOCIATIVE)	item = variable_assoc_get(shell.env, name, "0");
		if (item) value_add(value, item);
		return (0);
	}

#pragma endregion

#pragma region "Parse"

	#pragma region "Name"

		static int is_name_start(char c) {
			return (c == '_' || isalpha((unsigned char)c));
		}

		static int is_name_char(char c) {
			return (c == '_' || isalnum((unsigned char)c));
		}

		// Un nombre, un número o un especial, con su [índice] si es un nombre. Devuelve la longitud
		// leída, o 0 si en text no empieza un parámetro
		static size_t parse_name(const char *text, char **name, char **subscript) {
			size_t len = 0;

			*name = NULL;
			*subscript = NULL;
			if (is_name_start(text[0]))						while (is_name_char(text[len])) len++;
			else if (isdigit((unsigned char)text[0]))		while (isdigit((unsigned char)text[len])) len++;
			else if (text[0] && strchr("@*#?-$!", text[0]))	len = 1;
			if (!len) return (0);

			*name = strndup(text, len);
			if (!*name) return (0);
			if (!is_name_start(text[0]) || text[len] != '[') return (len);

			size_t	close = len + 1;
			int		depth = 1;
			while (text[close]) {
				if (text[close] == '[') depth++;
				if (text[close] == ']' && --depth == 0) break;
				close++;
			}
			if (!text[close]) return (len);

			*subscript = strndup(text + len + 1, close - len - 1);
			return (close + 1);
		}

	#pragma endregion

	#pragma region "Is Set"

		// -v y -R de test y [[ ]], como en bash: un nombre con o sin [índice] que tiene valor (en
		// un array, el elemento 0), o un número que no pasa de $#. Con reference, el nombre tiene
		// que ser una referencia (declare -n) a lo que sea
		// -v: con expand_key, la clave de un asociativo se expande otra vez (test -v sin
		// assoc_expand_once, como bash); sin él se usa tal cual ([[ -v ]], que ya la ha expandido)
		int parameter_is_set(const char *text, int reference, int expand_key) {
			long number = 0;

			if (reference) {
				t_var *var = variable_get(shell.env, text, 0);
				shell.error = 0;
				return (var && (var->flags & VAR_REFERENCE) && var->data.scalar);
			}
			if (!is_name_start(text[0])) {
				if (!executor_number(text, &number)) return (0);
				return (number >= 0 && number <= shell.env->argc);
			}

			char	*name = NULL, *subscript = NULL;
			size_t	len = parse_name(text, &name, &subscript);
			t_value	value = {0};
			int		set = 0;

			// El índice se expande: un hijo de una sustitución tiene que poder liberar el nombre
			t_cleanup name_cleanup, subscript_cleanup;
			expansion_hold(&name_cleanup, release_string, &name);
			expansion_hold(&subscript_cleanup, release_string, &subscript);
			t_var *assoc = NULL;
			if (len && !text[len] && subscript && !expand_key && strcmp(subscript, "@") && strcmp(subscript, "*")) {
				assoc = variable_get(shell.env, name, 1);
				if (assoc && !(assoc->flags & VAR_ASSOCIATIVE)) assoc = NULL;
			}
			if (assoc)															set = (variable_assoc_get(shell.env, name, subscript) != NULL);
			else if (len && !text[len] && value_get(name, subscript, &value) == 0)	set = value.set;
			cleanup_pop(&subscript_cleanup);
			cleanup_pop(&name_cleanup);

			shell.error = 0;
			value_free(&value);
			free(name);
			free(subscript);
			return (set);
		}

	#pragma endregion

	#pragma region "Free"

		static void brace_free(t_brace *brace) {
			free(brace->name);
			free(brace->subscript);
			memset(brace, 0, sizeof(t_brace));
		}

	#pragma endregion

	#pragma region "Special Forms"

		// ${#x}: # seguido de un parámetro completo. ${#} solo es $#, y ${#-x}, $# con -x
		static int parse_length(const char *body, t_brace *brace) {
			size_t len = parse_name(body + 1, &brace->name, &brace->subscript);

			if (len && !body[1 + len]) {
				brace->length = 1;
				brace->op = "";
				return (1);
			}
			brace_free(brace);
			return (0);
		}

		// ${!prefijo*}, ${!a[@]} y ${!x}. ${!} es $!
		static int parse_bang(const char *body, t_brace *brace) {
			size_t len = parse_name(body + 1, &brace->name, &brace->subscript);
			if (!len) return (0);

			const char *rest = body + 1 + len;
			if (is_name_start(body[1]) && !brace->subscript && (rest[0] == '*' || rest[0] == '@') && !rest[1]) {
				brace->prefix = rest[0];
				brace->op = "";
				return (1);
			}
			if (brace->subscript && !rest[0] && (!strcmp(brace->subscript, "@") || !strcmp(brace->subscript, "*"))) {
				brace->keys = 1;
				brace->op = "";
				return (1);
			}

			brace->indirect = 1;
			brace->op = rest;
			return (1);
		}

	#pragma endregion

	#pragma region "Brace"

		// Separa el texto de ${...}. Devuelve -1 si no empieza con un parámetro
		static int parse_brace(const char *body, t_brace *brace) {
			memset(brace, 0, sizeof(t_brace));

			if (body[0] == '#' && body[1] && parse_length(body, brace)) return (0);
			if (body[0] == '!' && body[1] && parse_bang(body, brace)) return (0);

			size_t len = parse_name(body, &brace->name, &brace->subscript);
			if (!len) return (brace_free(brace), -1);

			brace->op = body + len;
			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Forms"

	#pragma region "Length"

		// Caracteres de una cadena en el locale actual. Un byte que no forma un carácter cuenta como uno
		static long char_count(const char *value) {
			mbstate_t	state = {0};
			size_t		len = strlen(value);
			long		count = 0;

			for (size_t i = 0; i < len; ++count) {
				size_t size = mbrlen(value + i, len - i, &state);
				if (size == (size_t)-1 || size == (size_t)-2 || size == 0) {
					memset(&state, 0, sizeof(state));
					size = 1;
				}
				i += size;
			}
			return (count);
		}

		// ${#x} es la longitud en caracteres, y ${#a[@]}, ${#@} y ${#*}, el número de elementos
		static void form_length(t_value *value) {
			char	number[32];
			long	length = 0;

			if (value->list)		length = value->count;
			else if (value->count)	length = char_count(value->items[0]);

			value_free(value);
			snprintf(number, sizeof(number), "%ld", length);
			value_add(value, number);
		}

	#pragma endregion

	#pragma region "Prefix"

		static int compare_names(const void *a, const void *b) {
			return (strcmp(*(char *const *)a, *(char *const *)b));
		}

		// ${!prefijo*}: los nombres de las variables que empiezan por prefijo, ordenados
		static void form_prefix(const char *prefix, char kind, t_value *value) {
			size_t len = strlen(prefix);

			for (t_env *env = shell.env; env; env = env->parent)
				for (int i = 0; i < HASH_SIZE; ++i)
					for (t_var *var = env->variable[i]; var; var = var->next) {
						if (strncmp(var->key, prefix, len)) continue;

						int repeated = 0;
						for (int j = 0; j < value->count && !repeated; ++j)
							if (!strcmp(value->items[j], var->key)) repeated = 1;
						if (!repeated) value_add(value, var->key);
					}

			if (value->count) qsort(value->items, value->count, sizeof(char *), compare_names);
			value->list = 1;
			value->star = (kind == '*');
			value->set = (value->count > 0);
		}

	#pragma endregion

	#pragma region "Indirect"

		// ${!x}: el valor de x es el nombre del parámetro, que puede llevar índice. De una
		// referencia (declare -n) es el nombre al que apunta
		static int form_indirect(t_brace *brace) {
			t_var *var = variable_get(shell.env, brace->name, 0);
			t_value target = {0};

			if (var && (var->flags & VAR_REFERENCE) && !brace->subscript) {
				if (var->data.scalar) value_add(&target, var->data.scalar);
			}
			else if (value_get(brace->name, brace->subscript, &target)) return (-1);

			if (!target.count) {
				error_print("%s: invalid indirect expansion", brace->name);
				value_free(&target);
				expansion_discard();
				return (-1);
			}

			char	*name = NULL;
			char	*subscript = NULL;
			size_t	len = parse_name(target.items[0], &name, &subscript);
			if (!len || target.items[0][len]) {
				error_print("%s: invalid variable name", target.items[0]);
				free(name);
				free(subscript);
				value_free(&target);
				expansion_discard();
				return (-1);
			}
			value_free(&target);
			free(brace->name);
			free(brace->subscript);
			brace->name = name;
			brace->subscript = subscript;
			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Nounset"

	// set -u: un parámetro sin definir es un error, salvo $@ y $*, y salvo con -, =, ? o +
	static int nounset_error(const t_brace *brace, const t_value *value) {
		if (!shell.options.nounset || value->set) return (0);
		if (!strcmp(brace->name, "@") || !strcmp(brace->name, "*")) return (0);

		// ${#a[...]}, como bash: solo falla si la variable entera no existe o no tiene valor, y
		// el aviso lleva el nombre sin el índice. Un elemento que no existe mide 0
		if (brace->length && brace->subscript) {
			if (function_stack_count(brace->name) >= 0) return (0);
			t_var *var = variable_get(shell.env, brace->name, 1);
			if (var && !(var->flags & VAR_UNASSIGNED)) return (0);
			error_print("%s: unbound variable", brace->name);
			expansion_fatal_failure();
			return (1);
		}
		if (brace->subscript && (!strcmp(brace->subscript, "@") || !strcmp(brace->subscript, "*"))) return (0);

		const char *op = brace->op;
		if (op[0] == ':') op++;
		if (!brace->length && op[0] && strchr("-=?+", op[0])) return (0);

		if (isdigit((unsigned char)brace->name[0]))	error_print("$%s: unbound variable", brace->name);
		else if (brace->subscript)					error_print("%s[%s]: unbound variable", brace->name, brace->subscript);
		else										error_print("%s: unbound variable", brace->name);
		expansion_fatal();
		return (1);
	}

#pragma endregion

#pragma region "Expand"

	#pragma region "Bad Substitution"

		static int bad_substitution(const t_part *part) {
			error_print("${%.*s}: bad substitution", (int)part->len, part->value);
			expansion_discard();
			return (-1);
		}

	#pragma endregion

	#pragma region "Brace"

		static void release_value(void *data) {
			value_free(data);
		}

		static void release_brace(void *data) {
			brace_free(data);
		}

		// El valor queda apuntado mientras se expande la palabra de un operador
		static int expand_brace_value(t_expander *exp, const t_part *part, t_brace *brace, t_value *value);

		static int expand_brace(t_expander *exp, const t_part *part, t_brace *brace) {
			t_value		value = {0};
			t_cleanup	cleanup;

			expansion_hold(&cleanup, release_value, &value);
			int result = expand_brace_value(exp, part, brace, &value);
			cleanup_pop(&cleanup);
			value_free(&value);
			return (result);
		}

		// ${#a[@]} de un array con elementos: el contador del array, sin copiar los valores. Así
		// for ((i=0; i<${#a[@]}; i++)) no recorre el array en cada vuelta. Devuelve 1 si lo ha dado
		static int array_length(const t_brace *brace, t_value *value) {
			if (!brace->length || brace->op[0] || brace->indirect || !brace->subscript) return (0);
			if (strcmp(brace->subscript, "@") && strcmp(brace->subscript, "*")) return (0);
			if (function_stack_count(brace->name) >= 0) return (0);

			t_var *var = variable_get(shell.env, brace->name, 1);
			if (!variable_array_count(var)) return (0);

			char number[32];
			snprintf(number, sizeof(number), "%d", variable_array_count(var));
			value_add(value, number);
			return (1);
		}

		static int expand_brace_value(t_expander *exp, const t_part *part, t_brace *brace, t_value *value) {
			if (brace->prefix) {
				form_prefix(brace->name, brace->prefix, value);
				return (parameter_operator(exp, part, value, brace->name, NULL, ""));
			}
			if (brace->keys) {
				parameter_array_values(brace->name, value, 1);
				value->list = 1;
				value->star = (brace->subscript[0] == '*');
				return (parameter_operator(exp, part, value, brace->name, NULL, ""));
			}

			// ${!ref} de una referencia es el nombre al que apunta
			t_var *reference = NULL;
			if (brace->indirect && !brace->subscript) reference = variable_get(shell.env, brace->name, 0);
			if (reference && (reference->flags & VAR_REFERENCE)) {
				if (reference->data.scalar) value_add(value, reference->data.scalar);
			}
			else if (brace->indirect && form_indirect(brace)) return (-1);
			if (!value->count && array_length(brace, value)) return (parameter_operator(exp, part, value, brace->name, brace->subscript, brace->op));
			if (!value->count && value_get(brace->name, brace->subscript, value)) return (-1);
			if (nounset_error(brace, value)) return (-1);

			if (brace->length) {
				if (brace->op[0]) return (bad_substitution(part));
				form_length(value);
			}

			return (parameter_operator(exp, part, value, brace->name, brace->subscript, brace->op));
		}

	#pragma endregion

	#pragma region "Expand"

		// $nombre y ${...}. Devuelve -1 si falla, con el error avisado
		// Donde acaba de verdad un ${...}: el primer } que no es de otro ${, de una sustitución o
		// de unas comillas, como extract_dollar_brace_string de bash. El lexer cuenta todas las
		// llaves, así que ${x:-{a,b}} llega entero, pero bash lo expande como ${x:-{a,b} y }
		// Como dolbrace_state de bash: en qué parte del ${...} se está. Solo cuenta en modo POSIX
		// y entre comillas dobles, donde ' es texto salvo en el patrón de #, %, ^ y ,
		typedef enum e_brace_state { BRACE_PARAM, BRACE_OP, BRACE_WORD, BRACE_QUOTE, BRACE_QUOTE2 } t_brace_state;

		static t_brace_state brace_state_next(t_brace_state state, char c, size_t i) {
			const char *operators = "#%^,~:-=?+/";

			if (state == BRACE_PARAM && i > 1 && (c == '%' || c == '#' || c == '^' || c == ','))	return (BRACE_QUOTE);
			if (state == BRACE_PARAM && i > 1 && c == '/')										return (BRACE_QUOTE2);
			if (state == BRACE_PARAM && c && strchr(operators, c))								return (BRACE_OP);
			if (state == BRACE_OP && !(c && strchr(operators, c)))								return (BRACE_WORD);
			return (state);
		}

		// Salta lo que va entre comillas desde la que abre en i. Devuelve la posición de la que
		// cierra. En $'...' la barra escapa también la comilla
		static size_t skip_quoted(const t_part *part, size_t i, int ansi) {
			const char	*value = part->value;
			char		quote = value[i];

			for (i++; i < part->len && value[i] != quote; ++i)
				if (value[i] == '\\' && (quote != '\'' || ansi)) i++;
			return (i);
		}

		static size_t brace_end(const t_part *part) {
			const char		*value = part->value;
			int				nesting = 1;
			t_brace_state	state = BRACE_PARAM;

			for (size_t i = 0; i < part->len; ++i) {
				char c = value[i];
				if (c == '\\') {
					i++;
					continue;
				}
				if (c == '$' && value[i + 1] == '{') {
					nesting++;
					i++;
					continue;
				}
				if (c == '}' && --nesting == 0) return (i);
				if (c == '$' && value[i + 1] == '(') {
					int depth = 0;
					for (i++; i < part->len; ++i) {
						if (value[i] == '(') depth++;
						if (value[i] == ')' && --depth == 0) break;
					}
					continue;
				}
				// $'...' es ANSI-C sin comillas fuera, y dentro con extquote
				if (c == '$' && value[i + 1] == '\'' && (part->quote == QUOTE_NONE || shell.options.extquote)) {
					i = skip_quoted(part, i + 1, 1);
					continue;
				}
				// Como bash: ' entrecomilla también dentro de comillas dobles, salvo en modo POSIX
				int single_quotes = (part->quote == QUOTE_NONE || !shell.options.posix || state == BRACE_QUOTE);
				if (c == '`' || c == '"' || (c == '\'' && single_quotes)) {
					i = skip_quoted(part, i, 0);
					continue;
				}
				if (nesting == 1) state = brace_state_next(state, c, i);
			}
			return (part->len);
		}

		// Lo que sigue al } que cierra de verdad, con el } del final, se expande como texto de la
		// palabra en las mismas comillas
		static int expand_rest(t_expander *exp, const t_part *part, size_t end) {
			char *rest = ft_strjoin(part->value + end + 1, "}", J_FREE_NONE);
			if (!rest) return (expansion_discard(), -1);

			t_segment_mode mode = SEGMENT_WORD;
			if (part->quote != QUOTE_NONE) mode = SEGMENT_DOUBLE;
			int		error = 0;
			t_part	*parts = lex_segments(rest, strlen(rest), mode, &error);
			free(rest);
			if (error) return (expansion_discard(), -1);

			t_cleanup cleanup;
			expansion_hold(&cleanup, release_parts, &parts);
			int result = expand_parts(exp, parts, 0);
			cleanup_pop(&cleanup);
			part_free(parts);
			return (result);
		}

		int parameter_expand(t_expander *exp, const t_part *part) {
			t_brace brace;

			if (part->type == PART_BRACE) {
				size_t end = brace_end(part);
				if (end < part->len) {
					t_part shorter = *part;
					shorter.value = ft_strndup(part->value, end);
					if (!shorter.value) return (expansion_discard(), -1);
					shorter.len = end;
					shorter.next = NULL;
					t_cleanup cleanup;
					expansion_hold(&cleanup, release_string, &shorter.value);
					int result = parameter_expand(exp, &shorter);
					cleanup_pop(&cleanup);
					free(shorter.value);
					if (!result) result = expand_rest(exp, part, end);
					return (result);
				}
			}

			if (part->type == PART_PARAMETER) {
				memset(&brace, 0, sizeof(t_brace));
				brace.name = lex_strdup(part->value);
				brace.op = "";
			}
			else if (!part->len || parse_brace(part->value, &brace)) return (bad_substitution(part));

			t_cleanup cleanup;
			expansion_hold(&cleanup, release_brace, &brace);
			int result = expand_brace(exp, part, &brace);
			cleanup_pop(&cleanup);
			brace_free(&brace);
			return (result);
		}

	#pragma endregion

#pragma endregion
