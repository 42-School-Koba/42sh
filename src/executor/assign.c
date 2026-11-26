#pragma region "Includes"

	#include "executor/xtrace.h"
	#include "executor/executor.h"
	#include "executor/assign.h"
	#include "executor/function.h"
	#include "expansion/expansion.h"
	#include "internal/shell.h"
	#include "internal/localization.h"
	#include "utils/utils.h"

	#include <ctype.h>
	#include <limits.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Parse"

	// Separa nombre=valor, nombre+=valor y nombre[índice]=valor, cortando el texto. El índice
	// puede llevar = y corchetes dentro: a[x=1]=v. Devuelve 1 si no es una asignación
	// Separa nombre, índice y valor. Con equals >= 0 se sabe dónde está el = que los separa (lo da
	// la expansión, que distingue un ] entre comillas): el índice va hasta el ] de justo antes.
	// Sin él, el índice acaba en el ] que equilibra el primer [
	static int assignment_parse_at(char *text, t_assignment *assignment, long equals) {
		size_t len = 0;

		memset(assignment, 0, sizeof(t_assignment));
		while (text[len] && text[len] != '=' && text[len] != '[' && text[len] != '+') len++;
		if (!len) return (1);

		char *end = text + len;
		if (*end == '[') {
			char *close = NULL;
			if (equals >= 0) {
				close = text + equals - 1;
				if (*close == '+') close--;
				if (close <= end || *close != ']') return (1);
			} else {
				int depth = 0;
				close = end;
				while (*close) {
					if (*close == '[') depth++;
					if (*close == ']' && --depth == 0) break;
					close++;
				}
				if (!*close) return (1);
			}
			*close = '\0';
			assignment->subscript = end + 1;
			end = close + 1;
		}
		if (end[0] == '+' && end[1] == '=') {
			assignment->append = 1;
			*end++ = '\0';
		}
		if (*end != '=') return (1);

		*end = '\0';
		text[len] = '\0';
		assignment->name = text;
		assignment->value = end + 1;
		return (0);
	}


#pragma endregion

#pragma region "Error"

	// Los errores de una asignación, con el nombre del builtin delante si viene de declare o
	// local, como en bash. El de solo lectura va solo con el nombre, también desde readonly y
	// export, y en modo POSIX es un error de asignación de un builtin especial
	// Si una noassign (variable_noassign) es además de solo lectura
	static int noassign_readonly(const char *name) {
		if (function_stack_variable(name)) return ((function_stack_flags(name) & VAR_READONLY) != 0);

		const t_var *var = variable_get_stored(shell.env, name, 1);
		shell.error = 0;
		return (var && (var->flags & VAR_READONLY));
	}

	static int assignment_error(const char *builtin, const char *name, const char *subscript) {
		if (shell.error == E_VAR_ARITHMETIC) return (1);
		if (shell.error == E_VAR_READONLY) {
			subscript = NULL;
			if (builtin && (!strcmp(builtin, "readonly") || !strcmp(builtin, "export"))) {
				builtin = NULL;
				shell.builtin_failed = 1;
			}
		}

		char *shown = ft_strdup(name);
		if (subscript) shown = ft_strjoin_sep(shown, "[", subscript, J_FREE_VAL_1);
		if (subscript) shown = ft_strjoin(shown, "]", J_FREE_VAL_1);
		if (!shown) return (1);

		const char *message = "cannot assign";
		if (shell.error == E_VAR_READONLY)				message = "readonly variable";
		else if (shell.error == E_VAR_INVALID_INDEX)	message = "bad array subscript";
		else if (shell.error == E_VAR_INVALID_TYPE)		message = "cannot assign to an array";
		else if (shell.error == E_NO_MEMORY)			message = "memory allocation failed";

		// bad array subscript va sin el builtin delante, como en bash (declare a[-5]=1)
		if (builtin && shell.error != E_VAR_INVALID_INDEX)	error_print("%s: %s: %s", builtin, shown, message);
		else												error_print("%s: %s", shown, message);
		free(shown);
		return (1);
	}

#pragma endregion

#pragma region "Value"

	#pragma region "Index"

		// El índice de un array indexado: una expresión aritmética, y negativo cuenta desde el
		// mayor más uno. Devuelve -1 si no vale, con shell.error
		static long array_index(const char *name, const char *subscript) {
			long index = 0;

			if (arith_subscript(subscript, &index)) return (shell.error = E_VAR_ARITHMETIC, -1);
			if (index < 0) {
				long max = variable_array_max_index(variable_get(shell.env, name, 1));
				if (max >= 0) index = index_add(index, index_add(max, 1));
			}
			if (index < 0) return (shell.error = E_VAR_INVALID_INDEX, -1);
			return (index);
		}

	#pragma endregion

	#pragma region "Element"

		// nombre[índice]=valor: en un asociativo el índice es la clave, ya expandida
		static int assign_element(const char *name, const char *subscript, const char *value, int append, int local) {
			t_var *var = variable_get(shell.env, name, 1);

			shell.error = 0;
			// Un índice vacío no vale ni como clave ni como número, como en bash
			if (!*subscript) return (shell.error = E_VAR_INVALID_INDEX, 1);
			if (var && (var->flags & VAR_ASSOCIATIVE))
				return (variable_assoc_set(shell.env, name, subscript, value, append, local) != 0);

			long index = array_index(name, subscript);
			if (index < 0) return (1);
			return (variable_array_set(shell.env, name, index, value, append, local) != 0);
		}

	#pragma endregion

	#pragma region "Reference"

		// El nombre al que lleva una cadena de referencias (declare -n), aunque el último no
		// exista todavía: asignar a la referencia lo crea. Devuelve una copia
		static char *reference_target(const char *name) {
			return (variable_reference_target(shell.env, name));
		}

		// A través de una referencia a un elemento (declare -n r='a[1]') se asigna al elemento.
		// Una lista o un índice propio dan error, como en bash. Devuelve -1 si no es el caso
		static int assign_through_element(const char *target, const t_assignment *assignment, int is_list, int local, const char *builtin) {
			char *base = NULL, *subscript = NULL;
			if (!variable_array_reference(target, &base, &subscript)) return (-1);

			int failed = 1;
			if (is_list || assignment->subscript) error_print("`%s': not a valid identifier", target);
			else if ((failed = assign_element(base, subscript, assignment->value, assignment->append, local))) assignment_error(builtin, base, subscript);
			free(base);
			free(subscript);

			return (failed);
		}

	#pragma endregion

	#pragma region "Value"

		// nombre=valor y nombre+=valor. En un array es el elemento 0, como en bash
		static int assign_value(const char *name, const char *subscript, const char *value, int append, int flags, int local) {
			if (subscript) return (assign_element(name, subscript, value, append, local));

			t_var *var = variable_get_stored(shell.env, name, 1);
			shell.error = 0;
			if (var && (var->flags & VAR_ASSOCIATIVE))	return (variable_assoc_set(shell.env, name, "0", value, append, local) != 0);
			if (var && (var->flags & VAR_ARRAY))		return (variable_array_set(shell.env, name, 0, value, append, local) != 0);
			return (variable_scalar_set(shell.env, name, value, append, flags, local) != 0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Compound"

	// Un elemento de (...): con clave si se escribió [clave]=valor
	typedef struct s_element {
		char	*key;
		char	*value;
		int		append;					// [clave]+=valor
	} t_element;

	#pragma region "Unquote"

		// Quita las comillas que puso expand_compound, o las que lleve un texto como el de
		// declare a='(1 "2 3")': '...', "...", $'...' y la barra invertida
		static size_t unquote(const char *text, t_text *out, int stop_at_bracket) {
			size_t i = 0;

			while (text[i] && !isspace((unsigned char)text[i]) && !(stop_at_bracket && text[i] == ']')) {
				if (text[i] == '\\' && text[i + 1]) {
					text_append_char(out, text[i + 1]);
					i += 2;
				} else if (text[i] == '\'') {
					size_t end = i + 1;
					while (text[end] && text[end] != '\'') end++;
					text_append(out, text + i + 1, end - i - 1);
					i = end + (text[end] != '\0');
				} else if (text[i] == '$' && text[i + 1] == '\'') {
					size_t end = i + 2;
					while (text[end] && text[end] != '\'') end += 1 + (text[end] == '\\' && text[end + 1]);
					char *raw = ft_strndup(text + i + 2, end - i - 2);
					char *decoded = (raw) ? transform_escapes(raw) : NULL;
					if (decoded) text_append(out, decoded, strlen(decoded));
					free(raw);
					free(decoded);
					i = end + (text[end] != '\0');
				} else if (text[i] == '"') {
					i++;
					while (text[i] && text[i] != '"') {
						if (text[i] == '\\' && text[i + 1] && strchr("$`\"\\", text[i + 1])) i++;
						text_append_char(out, text[i++]);
					}
					i += (text[i] != '\0');
				}
				else text_append_char(out, text[i++]);
			}
			return (i);
		}

	#pragma endregion

	#pragma region "Parse"

		static void elements_free(t_element *elements, int count) {
			for (int i = 0; i < count; ++i) {
				free(elements[i].key);
				free(elements[i].value);
			}
			free(elements);
		}

		// Los elementos de una lista (...) sin los paréntesis, separados por blancos. El array
		// dobla su tamaño al llenarse: crecer de uno en uno copia la lista entera en cada
		// elemento cuando realloc no puede ampliar en el sitio
		static t_element *compound_parse(const char *list, int *count) {
			t_element	*elements = NULL;
			int			capacity = 0;
			size_t		i = 0;

			*count = 0;
			while (list[i]) {
				if (isspace((unsigned char)list[i])) {
					i++;
					continue;
				}

				if (*count == capacity) {
					int			grown_capacity = 16;
					if (capacity) grown_capacity = capacity * 2;
					t_element	*grown = realloc(elements, (size_t)grown_capacity * sizeof(t_element));
					if (!grown) return (elements_free(elements, *count), NULL);
					elements = grown;
					capacity = grown_capacity;
				}
				t_element *element = &elements[(*count)++];
				memset(element, 0, sizeof(t_element));

				t_text text = {0};
				if (list[i] == '[') {
					size_t used = unquote(list + i + 1, &text, 1);
					if (list[i + 1 + used] == ']' && (list[i + 2 + used] == '=' || (list[i + 2 + used] == '+' && list[i + 3 + used] == '='))) {
						element->key = text_take(&text);
						i += 2 + used;
						if (list[i] == '+') {
							element->append = 1;
							i++;
						}
						i++;
					}
					else text_free(&text);
				}
				i += unquote(list + i, &text, 0);
				element->value = text_take(&text);
			}

			return (elements);
		}

	#pragma endregion

	#pragma region "Associative"

		// En un asociativo, [clave]=valor, o desde bash 5.1 una lista de claves y valores
		static int compound_associative(const char *name, t_element *elements, int count, int local) {
			for (int i = 0; i < count; ++i) {
				const char	*key = elements[i].key;
				const char	*value = elements[i].value;

				if (!key) {
					key = elements[i].value;
					value = "";
					if (i + 1 < count) value = elements[++i].value;
				}
				if (!*key) return (shell.error = E_VAR_INVALID_INDEX, 1);
				if (variable_assoc_set(shell.env, name, key, value, elements[i].append, local)) return (1);
			}
			return (0);
		}

	#pragma endregion

	#pragma region "Indexed"

		// En un indexado, cada elemento va al índice siguiente, o al de su clave
		static int compound_indexed(const char *name, t_element *elements, int count, int append, int local) {
			long next = 0;

			if (append) next = index_add(variable_array_max_index(variable_get(shell.env, name, 1)), 1);

			for (int i = 0; i < count; ++i) {
				long index = next;
				if (elements[i].key) {
					index = array_index(name, elements[i].key);
					if (index < 0 && shell.error != E_VAR_INVALID_INDEX) return (1);
				}
				// Un índice negativo que no cabe se avisa con el elemento y se salta, como en bash
				// ([-5]=x: bad array subscript), y la orden sigue con los demás. También al pasar de
				// LONG_MAX, donde bash guarda índices negativos
				if (index < 0) {
					if (elements[i].key)	error_print("[%s]%s=%s: bad array subscript", elements[i].key, (elements[i].append) ? "+" : "", elements[i].value);
					else					error_print("%s: bad array subscript", name);
					shell.error = 0;
					continue;
				}
				if (variable_array_set(shell.env, name, index, elements[i].value, elements[i].append, local)) return (1);
				next = index_add(index, 1);
			}
			return (0);
		}

	#pragma endregion

	#pragma region "Assign"

		// nombre=(...) y nombre+=(...). Sin +=, los elementos anteriores desaparecen pero los
		// atributos se quedan; una escalar pasa a ser un array con su valor en el 0
		static int assign_compound(const char *name, const char *list, int append, int flags, int local) {
			t_var *var = variable_get(shell.env, name, 1);
			shell.error = 0;

			if (var && (var->flags & VAR_READONLY)) return (shell.error = E_VAR_READONLY, 1);
			if (!var) {
				if (variable_scalar_set(shell.env, name, NULL, 0, flags & ~VAR_READONLY, local)) return (1);
				if (variable_array_convert(shell.env, name, (flags & VAR_ASSOCIATIVE) != 0)) return (1);
			}
			else if (!append && variable_array_clear(shell.env, name)) return (1);
			else if (append && variable_array_convert(shell.env, name, (var->flags & VAR_ASSOCIATIVE) != 0)) return (1);

			// nombre=() también es una asignación: declare -p lo muestra con =()
			var = variable_get(shell.env, name, 1);
			if (var) var->flags &= ~VAR_UNASSIGNED;

			int			count = 0;
			t_element	*elements = compound_parse(list, &count);
			if (!elements && count) return (shell.error = E_NO_MEMORY, 1);

			var = variable_get(shell.env, name, 1);
			int failed = 0;
			if (var && (var->flags & VAR_ASSOCIATIVE))	failed = compound_associative(name, elements, count, local);
			else										failed = compound_indexed(name, elements, count, append, local);
			elements_free(elements, count);
			return (failed);
		}

	#pragma endregion

#pragma endregion

#pragma region "Text"

	// Una asignación ya expandida: nombre=valor, nombre+=valor, nombre[i]=valor o, con compound,
	// nombre=(...). builtin es el nombre que va delante de los errores (declare, local...), o
	// NULL. flags son los atributos de una variable nueva. Devuelve 1 si falla, con el error
	// avisado, y -1 si el texto no es una asignación
	// La clave de nombre[clave] en un asociativo, expandida otra vez (ASSIGN_EXPAND_KEY), como
	// assign_array_element de bash. NULL si no hay que cambiarla o si la expansión falla
	static char *expanded_key(const char *name, const char *subscript, int expand_key, int *failed) {
		*failed = 0;
		if (!(expand_key & ASSIGN_EXPAND_KEY) || !subscript) return (NULL);
		if (shell.options.assoc_expand_once && !(expand_key & ASSIGN_KEY_ALWAYS)) return (NULL);

		t_var *var = variable_get(shell.env, name, 1);
		shell.error = 0;
		if (!var || !(var->flags & VAR_ASSOCIATIVE)) return (NULL);
		char *key = expand_text(subscript, strlen(subscript), SEGMENT_WORD, 1);
		if (!key) *failed = 1;
		return (key);
	}

	int assign_text_at(const char *text, long equals, const char *builtin, int flags, int local, int compound) {
		char			*copy = ft_strdup(text);
		t_assignment	assignment;
		int				expand_key = flags & (ASSIGN_EXPAND_KEY | ASSIGN_KEY_ALWAYS);

		flags &= ~(ASSIGN_EXPAND_KEY | ASSIGN_KEY_ALWAYS);

		if (!copy) return (1);
		if (assignment_parse_at(copy, &assignment, equals) || variable_validate(assignment.name)) return (free(copy), -1);

		// A través de una referencia se asigna a la variable a la que apunta
		char *target = reference_target(assignment.name);
		if (!target) return (free(copy), 1);
		if (strcmp(target, assignment.name)) local = 0;

		size_t		len = strlen(assignment.value);
		int			failed = 0;
		int			is_list = (compound && len >= 2 && assignment.value[0] == '(' && assignment.value[len - 1] == ')');

		// Asignar a una noassign (FUNCNAME, BASH_ARGV, GROUPS...) no hace nada, como dice el
		// manual de bash, también con una lista (bash aborta la orden sin avisar; docs/manual/paginas/mejoras.md).
		// Con readonly, el error
		if (variable_noassign(shell.env, target)) {
			int readonly = noassign_readonly(target);
			if (readonly) {
				shell.error = E_VAR_READONLY;
				assignment_error(builtin, assignment.name, assignment.subscript);
			}
			free(target);
			free(copy);
			return (readonly);
		}
		// Sin builtin se queda el de quien llama (read, printf...), para los errores de declare -i
		const char	*context = arith_context(builtin);
		if (!builtin) arith_context(context);
		shell.error = 0;

		// Una referencia sin valor (declare -n r), como en bash: un elemento suelto es un error,
		// salvo con declare, y una lista le quita el atributo con un aviso
		t_var *empty = variable_reference_empty(shell.env, target);
		if (empty && assignment.subscript && !builtin) {
			const char *command = context;
			if (!command) command = arith_running();
			if (command)	error_print("%s: `': not a valid identifier", command);
			else			error_print("`': not a valid identifier");
			arith_context(context);
			free(target);
			free(copy);
			return (1);
		}
		if (empty && (is_list || assignment.subscript)) {
			error_print("warning: %s: removing nameref attribute", assignment.name);
			empty->flags &= ~VAR_REFERENCE;
		}

		// declare -n r='a[1]': el destino es un elemento
		if (strcmp(target, assignment.name)) {
			failed = assign_through_element(target, &assignment, is_list, local, builtin);
			if (failed >= 0) {
				arith_context(context);
				free(target);
				free(copy);
				return (failed);
			}
			failed = 0;
		}

		if (is_list && !assignment.subscript) {
			assignment.value[len - 1] = '\0';
			failed = assign_compound(target, assignment.value + 1, assignment.append, flags, local);
		}
		else {
			int		key_failed = 0;
			char	*key = expanded_key(target, assignment.subscript, expand_key, &key_failed);
			if (key_failed)	failed = 1;
			else			failed = assign_value(target, (key) ? key : assignment.subscript, assignment.value, assignment.append, flags, local);
			free(key);
		}
		arith_context(context);
		free(target);

		if (failed) assignment_error(builtin, assignment.name, assignment.subscript);
		free(copy);
		return (failed);
	}


	int assign_text(const char *text, const char *builtin, int flags, int local, int compound) {
		return (assign_text_at(text, -1, builtin, flags, local, compound));
	}

#pragma endregion

#pragma region "Indexed List"

	// read -a y mapfile: deja el array listo para recibir elementos. Uno de solo lectura o un
	// asociativo dan error, una escalar pasa a ser un array con su valor en el 0 y, con clear,
	// los elementos anteriores desaparecen pero los atributos se quedan. Devuelve el nombre de
	// verdad, a través de las referencias, que hay que liberar, o NULL con el error avisado
	char *assign_array_prepare(const char *name, const char *builtin, int clear) {
		char *target = reference_target(name);
		if (!target) return (NULL);

		// Una referencia sin valor (declare -n r) deja de serlo, con el aviso de bash
		t_var *empty = variable_reference_empty(shell.env, target);
		if (empty) {
			error_print("warning: %s: removing nameref attribute", name);
			empty->flags &= ~VAR_REFERENCE;
		}

		// En una noassign (FUNCNAME, GROUPS...), los elementos no se guardan y no es un error,
		// salvo con readonly
		if (variable_noassign(shell.env, target)) {
			if (!noassign_readonly(target)) return (target);
			shell.error = E_VAR_READONLY;
			assignment_error(NULL, name, NULL);
			return (free(target), NULL);
		}

		t_var *var = variable_get(shell.env, target, 1);
		shell.error = 0;
		if (var && (var->flags & VAR_READONLY)) {
			shell.error = E_VAR_READONLY;
			assignment_error(NULL, name, NULL);
			return (free(target), NULL);
		}
		if (var && (var->flags & VAR_ASSOCIATIVE)) {
			error_print("%s: %s: not an indexed array", builtin, name);
			return (free(target), NULL);
		}

		int flags = 0;
		if (shell.options.allexport) flags = VAR_EXPORTED;

		int failed = 0;
		if (!var)		failed = (variable_scalar_set(shell.env, target, NULL, 0, flags, 0) || variable_array_convert(shell.env, target, 0));
		else if (clear)	failed = (variable_array_clear(shell.env, target) != 0);
		else			failed = (variable_array_convert(shell.env, target, 0) != 0);
		if (failed) {
			assignment_error(NULL, name, NULL);
			return (free(target), NULL);
		}

		var = variable_get(shell.env, target, 1);
		if (var) var->flags &= ~VAR_UNASSIGNED;
		return (target);
	}

	// Un elemento de un array preparado con assign_array_prepare. Devuelve 1 si falla, con el
	// error avisado
	int assign_array_element(const char *name, long index, const char *value) {
		char subscript[32];

		shell.error = 0;
		if (!variable_array_set(shell.env, name, index, value, 0, 0)) return (0);
		snprintf(subscript, sizeof(subscript), "%ld", index);
		assignment_error(NULL, name, subscript);
		return (1);
	}

#pragma endregion

#pragma region "Permanent"

	static t_saved_var *saved_new(const char *name, const t_var *var);

	#pragma region "Word"

		static int assign_word(const t_word *word, int extra_flags) {
			int		compound = (word->flags & TOKEN_FLAG_ARRAY) != 0;
			char	*text = NULL;
			long	equals = -1;

			if (compound)	text = expand_compound(word);
			else			text = expand_assignment_at(word, &equals);
			if (!text) return (ASSIGN_EXPANSION);
			xtrace_assignment((compound) ? word->text : text, compound);

			int flags = extra_flags;
			if (shell.options.allexport) flags |= VAR_EXPORTED;

			// Una expresión de declare -i que falla es un error de expansión, como en bash
			int failed = assign_text_at(text, equals, NULL, flags, 0, compound);
			free(text);
			if (failed > 0 && shell.error == E_VAR_ARITHMETIC) return (ASSIGN_EXPANSION);
			return (failed > 0);
		}

	#pragma endregion

	#pragma region "Permanent"

		// Una orden sin comando, o un builtin especial en modo POSIX: las variables se quedan en
		// el shell. Se para en la primera que falla. Devuelve 1 si alguna ha fallado
		int assign_permanent(const t_word *assigns) {
			for (const t_word *word = assigns; word; word = word->next) {
				int failed = assign_word(word, 0);
				if (failed) return (failed);
			}
			return (0);
		}

		// Delante de un builtin especial en modo POSIX: se quedan en el shell, como siempre, y
		// además exportadas, como en bash. saved_list guarda lo que había antes, porque las
		// redirecciones del builtin lo ven a ellas (temporary_hide)
		int assign_special(const t_word *assigns, t_saved_var **saved_list) {
			for (const t_word *word = assigns; word; word = word->next) {
				// El nombre, que va tal cual delante del =. No se queda en el heap mientras se expande
				// el valor: un $(...) crea un hijo que saldría sin liberarlo
				char			*name = ft_strdup(word->text);
				t_assignment	assignment;
				t_saved_var		*saved = NULL;
				size_t			name_len = 0;
				int				dynamic = 0;

				if (name && !assignment_parse_at(name, &assignment, lex_assignment_end(word->text))) {
					name_len = strlen(assignment.name);
					if (!(word->flags & TOKEN_FLAG_ARRAY) && !assignment.subscript) {
						t_var *var = variable_get(shell.env, assignment.name, 0);
						// Una dinámica no se guarda ni se vuelve a leer: cada lectura gastaría un
						// RANDOM recién sembrado. assign_word ya la exporta
						dynamic = (var && (var->flags & VAR_DYNAMIC));
						if (!var || !(var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE | VAR_REFERENCE | VAR_DYNAMIC))) saved = saved_new(assignment.name, var);
					}
				}
				free(name);
				if (saved) {
					saved->next = *saved_list;
					*saved_list = saved;
				}

				int failed = assign_word(word, VAR_EXPORTED);
				if (saved) saved->scope = variable_scope(shell.env, saved->name);
				if (failed) return (failed);

				// También un array, que assign_text no exporta: bash da declare -ax
				t_var *bound = NULL;
				if (name_len && !dynamic) {
					name = ft_strndup(word->text, name_len);
					if (name) bound = variable_get(shell.env, name, 0);
					free(name);
				}
				if (bound) bound->flags |= VAR_EXPORTED;
				if (!saved) bound = NULL;
				if (bound && bound->data.scalar) {
					saved->temporary = ft_strdup(bound->data.scalar);
					saved->temporary_flags = bound->flags;
				}
			}
			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Temporary"

	#pragma region "Free"

		void saved_free(t_saved_var *saved) {
			while (saved) {
				t_saved_var *next = saved->next;
				free(saved->name);
				free(saved->value);
				free(saved->temporary);
				free(saved);
				saved = next;
			}
		}

	#pragma endregion

	#pragma region "Save"

		static t_saved_var *saved_new(const char *name, const t_var *var) {
			t_saved_var *saved = calloc(1, sizeof(t_saved_var));
			if (!saved) return (NULL);

			saved->name = ft_strdup(name);
			if (var) {
				saved->existed = 1;
				saved->flags = var->flags;
				if (var->data.scalar) saved->value = ft_strdup(var->data.scalar);
			}
			if (!saved->name || (var && var->data.scalar && !saved->value)) {
				saved_free(saved);
				return (NULL);
			}
			return (saved);
		}

	#pragma endregion

	#pragma region "Word"

		// Las variables de un array o con índice no se tocan: no hay entorno temporal para ellas
		// Cuánto ocupa nombre[índice] al principio de una asignación, sin el = ni el +=
		static size_t target_length(const char *text) {
			int end = lex_assignment_end(text);
			if (end <= 0) return (strlen(text));
			if (text[end - 1] == '+') end--;
			return ((size_t)end);
		}

		static int assign_temporary_word(const t_word *word, t_saved_var **saved_list) {
			long			equals = -1;
			char			*text = expand_assignment_at(word, &equals);
			t_assignment	assignment;

			if (!text) return (ASSIGN_EXPANSION);
			xtrace_assignment((word->flags & TOKEN_FLAG_ARRAY) ? word->text : text, (word->flags & TOKEN_FLAG_ARRAY) != 0);
			if ((word->flags & TOKEN_FLAG_ARRAY) || assignment_parse_at(text, &assignment, equals)) return (free(text), 0);
			// Un elemento no puede ir al entorno de un comando: se avisa con el texto original, sin
			// expandir el índice, como en bash, y se sigue
			if (assignment.subscript) {
				error_print("`%.*s': not a valid identifier", (int)target_length(word->text), word->text);
				return (free(text), 1);
			}

			// Una de la pila no cambia ni va al entorno del comando; con readonly, el error
			if (function_stack_variable(assignment.name)) {
				int readonly = (function_stack_flags(assignment.name) & VAR_READONLY) != 0;
				if (readonly) {
					shell.error = E_VAR_READONLY;
					assignment_error(NULL, assignment.name, NULL);
				}
				return (free(text), readonly);
			}

			shell.error = 0;
			t_var *var = variable_get(shell.env, assignment.name, 0);
			if (var && (var->flags & VAR_READONLY)) {
				shell.error = E_VAR_READONLY;
				assignment_error(NULL, assignment.name, NULL);
				return (free(text), 1);
			}
			if (var && (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE | VAR_REFERENCE))) return (free(text), 0);

			t_saved_var *saved = saved_new(assignment.name, var);
			if (!saved) {
				shell.error = E_NO_MEMORY;
				assignment_error(NULL, assignment.name, NULL);
				return (free(text), 1);
			}
			saved->next = *saved_list;
			*saved_list = saved;
			saved->scope = variable_scope(shell.env, assignment.name);

			// Como en bash, el valor temporal va tal cual, sin -i, -l, -u ni -c: los atributos
			// vuelven con el resto de la variable en restore_temporary. Una dinámica también es un
			// valor como otro mientras dura la orden (SECONDS=100 cmd ve siempre 100, RANDOM=5 cmd
			// ve 5), sin contar de nuevo ni sembrar: al deshacerla sigue como antes
			if (var) var->flags &= ~(VAR_INTEGER | VAR_LOWER | VAR_UPPER | VAR_CAPITAL | VAR_DYNAMIC);
			// Las opciones del modo POSIX vuelven a como estaban al acabar la orden, como en bash
			if (!strcmp(assignment.name, "POSIXLY_CORRECT")) posix_save_options();
			int failed = variable_scalar_set(shell.env, assignment.name, assignment.value, assignment.append, VAR_EXPORTED, 0);
			if (failed) assignment_error(NULL, assignment.name, NULL);
			// Una nueva va al ámbito global: ahí se deshace, aunque luego la tape una local
			if (!failed) saved->scope = variable_scope(shell.env, assignment.name);
			// El valor que ha quedado, ya con +=, para volver a ponerlo tras las redirecciones
			t_var *bound = variable_get(shell.env, assignment.name, 0);
			if (!failed && bound && bound->data.scalar) {
				saved->temporary = ft_strdup(bound->data.scalar);
				saved->temporary_flags = bound->flags;
			}
			free(text);
			return (failed);
		}

	#pragma endregion

	#pragma region "Temporary"

		// Delante de un comando externo o de un builtin: cada variable se guarda, se asigna
		// exportada y restore_temporary la deja como estaba. Una que falla se avisa y se sigue,
		// como en bash. Devuelve 1 si alguna ha fallado
		int assign_temporary(const t_word *assigns, t_saved_var **saved_list) {
			int failed = 0;

			for (const t_word *word = assigns; word; word = word->next) {
				int result = assign_temporary_word(word, saved_list);
				if (result == ASSIGN_EXPANSION) return (result);
				if (result) failed = 1;
			}
			return (failed);
		}

	#pragma endregion

	#pragma region "Hide"

		// La variable de la asignación temporal, en su ámbito, aunque una local la tape (x=1
		// local x en una función): o NULL si ya no está
		static t_var *saved_variable(const t_saved_var *saved) {
			if (!saved->scope || variable_scope(saved->scope, saved->name) != saved->scope) return (NULL);
			t_var *var = variable_get_stored(saved->scope, saved->name, 0);
			shell.error = 0;
			return (var);
		}

		// La crea vacía en su ámbito, si se ha borrado mientras se ejecutaba la orden
		static t_var *saved_create(const t_saved_var *saved) {
			t_var *var = saved_variable(saved);
			if (var || !saved->scope) return (var);

			variable_scalar_set(saved->scope, saved->name, "", 0, 0, 1);
			return (saved_variable(saved));
		}

		// Una variable vuelve a lo que tenía antes de su asignación temporal. Con take, el valor
		// guardado pasa a la variable; si no, se copia, para poder poner otra vez el temporal
		static void saved_restore(t_saved_var *saved, int take) {
			t_var *var = saved_variable(saved);

			if (!saved->existed) {
				if (var) {
					var->flags &= ~VAR_READONLY;
					variable_unset(saved->scope, saved->name, 0);
				}
				return;
			}

			var = saved_create(saved);
			if (!var) return;
			if (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) return;

			char *value = saved->value;
			if (!take && value) value = ft_strdup(value);
			free(var->data.scalar);
			var->data.scalar = value;
			var->flags = saved->flags;
			dynamic_restored(var);
			if (take) saved->value = NULL;
			if (var->data.scalar) specials_set(shell.env, saved->name, var->data.scalar);
		}

		// Las redirecciones de un comando ven las variables de antes de sus asignaciones
		// temporales, como en bash (expanding_redir): x=b cmd > $x escribe en el $x de antes.
		// La lista va de la última asignación a la primera, así con a=1 a=2 queda el original
		void temporary_hide(t_saved_var *saved_list) {
			locale_quiet(1);
			options_quiet(1);
			for (t_saved_var *saved = saved_list; saved; saved = saved->next) saved_restore(saved, 0);
			options_quiet(0);
			locale_quiet(0);
		}

		// Después de las redirecciones, otra vez los valores de las asignaciones, con sus
		// atributos, de la primera a la última
		void temporary_show(t_saved_var *saved_list) {
			if (!saved_list) return;
			temporary_show(saved_list->next);
			if (!saved_list->temporary) return;

			t_var *var = saved_create(saved_list);
			if (!var) return;
			char *value = ft_strdup(saved_list->temporary);
			if (!value) return;
			free(var->data.scalar);
			var->data.scalar = value;
			var->flags = saved_list->temporary_flags;
			dynamic_restored(var);
			locale_quiet(1);
			options_quiet(1);
			specials_set(shell.env, saved_list->name, var->data.scalar);
			options_quiet(0);
			locale_quiet(0);
		}

	#pragma endregion

	#pragma region "Restore"

		// En orden inverso, así con a=1 a=2 la última restauración deja el valor original
		void restore_temporary(t_saved_var **saved_list) {
			for (t_saved_var *saved = *saved_list; saved; saved = saved->next) saved_restore(saved, 1);

			saved_free(*saved_list);
			*saved_list = NULL;
		}

	#pragma endregion

	#pragma region "Propagate"

		// Las órdenes que se ejecutan en el shell con asignaciones temporales, de la más interna a
		// la de fuera
		static t_temporary_frame *g_frames;

		void temporary_frame_push(t_temporary_frame *frame, t_saved_var **list, t_temporary_kind kind) {
			frame->list = list;
			frame->kind = kind;
			frame->next = g_frames;
			g_frames = frame;
		}

		// Sale de la pila esté donde esté, y si ya no está no hace nada: una orden que se corta la
		// quita al limpiarse
		void temporary_frame_pop(t_temporary_frame *frame) {
			for (t_temporary_frame **link = &g_frames; *link; link = &(*link)->next) {
				if (*link != frame) continue;
				*link = frame->next;
				frame->next = NULL;
				return;
			}
		}

		// La asignación más reciente de name en la orden
		static const t_saved_var *frame_find(const t_temporary_frame *frame, const char *name) {
			for (const t_saved_var *saved = *frame->list; saved; saved = saved->next)
				if (!strcmp(saved->name, name)) return (saved);
			return (NULL);
		}

		// Quita de la orden las asignaciones de name, que ya no se deshacen. Lo que había antes de
		// la más antigua, la última de la lista, queda en original
		static void frame_drop(t_temporary_frame *frame, const char *name, t_saved_var *original) {
			t_saved_var **link = frame->list;

			while (*link) {
				t_saved_var *saved = *link;
				if (strcmp(saved->name, name)) {
					link = &saved->next;
					continue;
				}
				*link = saved->next;
				original->existed = saved->existed;
				original->flags = saved->flags;
				saved->next = NULL;
				saved_free(saved);
			}
		}

		// Si la variable que se ve desde aquí es la de una asignación temporal todavía activa
		int temporary_visible(const char *name) {
			t_env *scope = variable_scope(shell.env, name);
			if (!scope) return (0);

			for (const t_temporary_frame *frame = g_frames; frame; frame = frame->next) {
				const t_saved_var *saved = frame_find(frame, name);
				if (saved) return (saved->scope == scope);
			}
			return (0);
		}

		// export, readonly, declare -x y declare -r, antes de poner el atributo, como
		// set_var_attribute de bash: si la variable que ven es la de una asignación temporal, se
		// queda en el shell con el valor temporal y los atributos de antes (declare -i x; x=1+1
		// export x la deja en 2). La de una función pasa también a la de la función que la ha
		// llamado, si es la misma variable; la de eval o ., y la de dentro de ellos, no se queda
		void temporary_propagate(const char *name) {
			t_env		*scope = variable_scope(shell.env, name);
			t_saved_var	original = {0};
			int			dropped = 0;

			if (!scope) return;
			for (t_temporary_frame *frame = g_frames; frame; frame = frame->next) {
				const t_saved_var *saved = frame_find(frame, name);
				if (!saved) continue;
				if (frame->kind == TEMPORARY_SOURCE || saved->scope != scope) break;
				frame_drop(frame, name, &original);
				dropped = 1;
				if (frame->kind == TEMPORARY_BUILTIN) break;
			}
			if (!dropped) return;

			// Los atributos que la asignación temporal quitó vuelven, y el valor se guarda otra
			// vez con ellos
			t_var *var = variable_get_stored(scope, name, 0);
			shell.error = 0;
			if (!var || (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE | VAR_REFERENCE))) return;
			if (original.existed) var->flags |= original.flags & ~VAR_FRESH;
			if (!var->data.scalar) return;

			char *value = ft_strdup(var->data.scalar);
			variable_scalar_set(scope, name, value, 0, 0, 1);
			free(value);
			shell.error = 0;
			var = variable_get_stored(scope, name, 0);
			shell.error = 0;
			if (var && var->data.scalar) specials_set(shell.env, name, var->data.scalar);
		}

	#pragma endregion

#pragma endregion
