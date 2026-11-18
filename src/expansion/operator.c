#define _GNU_SOURCE

#pragma region "Includes"

	#include "expansion/expansion.h"
	#include "expansion/pattern.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <ctype.h>
	#include <limits.h>
	#include <stdlib.h>
	#include <string.h>
	#include <wchar.h>
	#include <wctype.h>

#pragma endregion

// Los operadores de ${...}: lo que va detrás del nombre. Los patrones se comparan con el motor
// de pattern.c, sobre la cadena pasada una vez a caracteres anchos, y los números son
// expresiones aritméticas

#pragma region "Helpers"

	#pragma region "Boundary"

		// Un corte que no parte un carácter UTF-8
		static int is_boundary(const char *value, size_t index) {
			return (((unsigned char)value[index] & 0xC0) != 0x80);
		}

		static size_t next_boundary(const char *value, size_t index, size_t len) {
			index++;
			while (index < len && !is_boundary(value, index)) index++;
			return (index);
		}

	#pragma endregion

	#pragma region "Pattern"

		// El patrón compilado con extglob si está activa. nocasematch solo cuenta en ${x/p/r},
		// como en bash
		static t_pattern *operator_pattern(const char *text, int casefold) {
			int flags = PATTERN_DEFAULT;

			if (shell.options.extglob)				flags |= PATTERN_EXTGLOB;
			if (casefold && shell.options.nocasematch)	flags |= PATTERN_CASEFOLD;
			return (pattern_compile(text, flags));
		}

		// El patrón de un operador, ya expandido y compilado, o NULL con el error avisado
		static t_pattern *operator_pattern_text(const char *text, size_t len, int casefold) {
			char *expanded = expand_text_pattern(text, len);
			if (!expanded) return (NULL);

			t_pattern *pattern = operator_pattern(expanded, casefold);
			free(expanded);
			return (pattern);
		}

	#pragma endregion

	#pragma region "Release"

		static void release_pattern(void *data) {
			t_pattern **pattern = data;

			pattern_free(*pattern);
			*pattern = NULL;
		}

	#pragma endregion

	#pragma region "Is Null"

		// Sin definir, o definido y vacío. $@ y a[@] están vacíos si no tienen elementos o si
		// todos unidos no dan nada
		static int value_is_null(const t_value *value) {
			if (!value->set || !value->count) return (1);
			if (!value->list) return (!value->items[0][0]);

			for (int i = 0; i < value->count; ++i)
				if (value->items[i][0]) return (0);
			return (value->count == 1);
		}

	#pragma endregion

	#pragma region "Map"

		// Aplica una función a cada elemento del valor
		static int value_map(t_value *value, char *(*function)(const char *, void *), void *context) {
			for (int i = 0; i < value->count; ++i) {
				char *result = function(value->items[i], context);
				if (!result) return (-1);
				free(value->items[i]);
				value->items[i] = result;
			}
			return (0);
		}

	#pragma endregion

	#pragma region "Display Name"

		// Nombre de un parámetro en los errores, como bash: 1, a[2] o x
		static char *display_name(const char *name, const char *subscript) {
			t_text out = {0};

			text_append(&out, name, strlen(name));
			if (subscript) {
				text_append_char(&out, '[');
				text_append(&out, subscript, strlen(subscript));
				text_append_char(&out, ']');
			}
			return (text_take(&out));
		}

	#pragma endregion

#pragma endregion

#pragma region "Emit"

	// Añade el valor al expansor. "$@" da un campo por elemento, y ninguno si no hay; "$*", un
	// solo campo unido con IFS. Sin comillas, cada elemento se divide en palabras por separado
	static void value_emit(t_expander *exp, const t_value *value, int quoted) {
		t_mask mask = MASK_EXPANDED;
		if (quoted) mask = MASK_QUOTED;

		if (!value->list) {
			if (value->count)	expander_append(exp, value->items[0], strlen(value->items[0]), mask);
			else if (quoted)	expander_append(exp, "", 0, MASK_QUOTED);
			return;
		}

		if ((exp->flags & EXPAND_SINGLE) || (quoted && value->star)) {
			char *joined = value_join(value, value->star);
			expander_append(exp, joined, strlen(joined), mask);
			free(joined);
			return;
		}

		for (int i = 0; i < value->count; ++i) {
			if (i && (quoted || exp->have)) expander_close(exp);
			expander_append(exp, value->items[i], strlen(value->items[i]), mask);
		}
	}

#pragma endregion

#pragma region "Default"

	#pragma region "Word"

		// La palabra de ${x:-palabra} y ${x:+palabra}, expandida en el sitio: sin comillas se
		// divide en palabras entera, también lo que se escribió literal (${u:-a   b} da dos campos)
		static int word_emit(t_expander *exp, const char *word, int quoted) {
			int				error = 0;
			t_segment_mode	mode = SEGMENT_WORD;

			if (quoted) mode = SEGMENT_BRACE;
			t_part *parts = lex_segments(word, strlen(word), mode, &error);
			if (error) {
				error_print("%s: bad substitution", word);
				expansion_discard();
				return (-1);
			}

			if (quoted) expander_append(exp, "", 0, MASK_QUOTED);
			t_mask		saved = exp->literal;
			t_cleanup	cleanup;
			if (!quoted) exp->literal = MASK_EXPANDED;
			expansion_hold(&cleanup, release_parts, &parts);
			int result = expand_parts(exp, parts, !quoted);
			cleanup_pop(&cleanup);
			exp->literal = saved;
			part_free(parts);
			return (result);
		}

	#pragma endregion

	#pragma region "Assign"

		// ${x:=palabra}: asigna y da el valor nuevo. Los posicionales y los especiales no se pueden
		static int default_assign_to(t_value *value, const char *name, const char *subscript, const char *word, int quoted) {
			if (!isalpha((unsigned char)name[0]) && name[0] != '_') {
				error_print("$%s: cannot assign in this way", name);
				expansion_discard();
				return (-1);
			}

			t_segment_mode mode = SEGMENT_WORD;
			if (quoted) mode = SEGMENT_BRACE;
			char *text = expand_text(word, strlen(word), mode, !quoted);
			if (!text) return (-1);

			int type = 0;
			if (shell.options.allexport) type = VAR_EXPORTED;

			int failed = 0;
			shell.error = 0;
			// Un elemento de una referencia sin valor (declare -n r), como en bash
			if (subscript && variable_reference_empty(shell.env, name)) {
				error_print("`': not a valid identifier");
				free(text);
				expansion_discard_assign();
				return (-1);
			}
			if (subscript) {
				t_var *var = variable_get(shell.env, name, 1);
				if (var && (var->flags & VAR_ASSOCIATIVE)) failed = variable_assoc_set(shell.env, name, subscript, text, 0, 0);
				else {
					long index = 0;
					if (arith_subscript(subscript, &index)) {
						free(text);
						return (-1);
					}
					failed = index < 0 || variable_array_set(shell.env, name, index, text, 0, 0);
				}
			}
			else failed = variable_scalar_set(shell.env, name, text, 0, type, 0);

			if (failed) {
				char *shown = display_name(name, subscript);
				// Una expresión de declare -i que falla ya está avisada. Un elemento de uno de solo
				// lectura se avisa con el nombre del array, como en bash
				if (shell.error == E_VAR_READONLY)			error_print("%s: readonly variable", name);
				else if (shell.error != E_VAR_ARITHMETIC)	error_print("%s: bad array subscript", shown);
				free(shown);
				free(text);
				// Descarta con 2, como en bash. Un error de declare -i ya ha vuelto a la entrada
				// principal (arith_abandon), y eso se queda
				if (shell.error == E_VAR_ARITHMETIC)	arith_discard();
				else									expansion_discard_assign();
				return (-1);
			}

			value_free(value);
			value_add(value, text);
			free(text);
			return (0);
		}

		// Con una referencia a un elemento (declare -n r='a[1]'), se asigna al elemento
		static int default_assign(t_value *value, const char *name, const char *subscript, const char *word, int quoted) {
			char *base = NULL, *element = NULL;
			if (subscript || !variable_reference_element(shell.env, name, &base, &element))
				return (default_assign_to(value, name, subscript, word, quoted));

			t_cleanup base_cleanup, element_cleanup;
			expansion_hold(&base_cleanup, release_string, &base);
			expansion_hold(&element_cleanup, release_string, &element);
			int result = default_assign_to(value, base, element, word, quoted);
			cleanup_pop(&element_cleanup);
			cleanup_pop(&base_cleanup);
			free(base);
			free(element);

			return (result);
		}

	#pragma endregion

	#pragma region "Error"

		// ${x:?palabra}: avisa con la palabra, o con el mensaje de bash, y termina un shell no interactivo.
		// Como bash, la palabra se expande como si no llevara comillas, también entre comillas
		// dobles ("${x:?'a'}" avisa con a), con la tilde y sin dividirla
		static int default_error(const char *name, const char *subscript, const char *word, int colon, int quoted) {
			char *message = NULL;

			if (word[0]) {
				t_segment_mode mode = SEGMENT_WORD;
				if (quoted) mode = SEGMENT_MESSAGE;
				message = expand_text(word, strlen(word), mode, 1);
				if (!message) return (-1);
			}
			else if (colon)	message = lex_strdup("parameter null or not set");
			else			message = lex_strdup("parameter not set");

			char *shown = display_name(name, subscript);
			error_print("%s: %s", shown, message);
			free(shown);
			free(message);
			expansion_fatal();
			return (-1);
		}

	#pragma endregion

	#pragma region "Default"

		// -, =, ? y +, con : delante para tratar igual lo vacío que lo no definido
		static int operator_default(t_expander *exp, t_value *value, const char *name, const char *subscript, const char *op, int quoted) {
			int			colon = (op[0] == ':');
			char		kind = op[colon];
			const char	*word = op + colon + 1;
			int			missing = !value->set;

			if (colon) missing = value_is_null(value);

			if (kind == '+') {
				if (!missing) return (word_emit(exp, word, quoted));
				if (quoted) expander_append(exp, "", 0, MASK_QUOTED);
				return (0);
			}
			if (!missing) return (value_emit(exp, value, quoted), 0);

			if (kind == '-') return (word_emit(exp, word, quoted));
			if (kind == '?') return (default_error(name, subscript, word, colon, quoted));
			if (default_assign(value, name, subscript, word, quoted)) return (-1);
			value_emit(exp, value, quoted);
			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Remove"

	typedef struct s_remove {
		const t_pattern	*pattern;
		int				suffix;			// % y %%
		int				longest;		// ## y %%
	} t_remove;

	// # y ## quitan el prefijo más corto o más largo que coincide; % y %%, el sufijo
	static char *remove_one(const char *value, void *context) {
		const t_remove	*remove = context;
		t_subject		subject;

		if (subject_init(&subject, value, strlen(value))) return (lex_strdup(value));
		for (size_t step = 0; step <= subject.len; ++step) {
			size_t cut = step;
			if (remove->longest != remove->suffix) cut = subject.len - step;

			int matches = 0;
			if (remove->suffix)	matches = pattern_test_range(remove->pattern, &subject, cut, subject.len);
			else				matches = pattern_test_range(remove->pattern, &subject, 0, cut);
			if (!matches) continue;

			char *result = NULL;
			if (remove->suffix)	result = strndup(value, subject.offsets[cut]);
			else				result = lex_strdup(value + subject.offsets[cut]);
			subject_free(&subject);
			return (result);
		}

		subject_free(&subject);
		return (lex_strdup(value));
	}

	static int operator_remove(t_value *value, const char *op) {
		t_remove	remove = {0};
		size_t		skip = 1;

		remove.suffix = (op[0] == '%');
		if (op[1] == op[0]) {
			remove.longest = 1;
			skip = 2;
		}

		t_pattern *pattern = operator_pattern_text(op + skip, strlen(op + skip), 0);
		if (!pattern) return (-1);

		remove.pattern = pattern;
		int result = value_map(value, remove_one, &remove);
		pattern_free(pattern);
		return (result);
	}

#pragma endregion

#pragma region "Replace"

	typedef struct s_replace {
		const t_pattern	*pattern;
		int				empty;			// el patrón está vacío
		t_field			*replacement;	// con su máscara: & sin comillas es lo encontrado
		int				all;			// //
		int				anchor;			// '#', '%' o 0
	} t_replace;

	#pragma region "Separator"

		// La / que separa el patrón del reemplazo: la primera fuera de comillas y de expansiones
		static size_t find_separator(const char *text) {
			char	quote = 0;
			int		depth = 0;

			for (size_t i = 0; text[i]; ++i) {
				char c = text[i];

				if (c == '\\' && quote != '\'' && text[i + 1])	{ i++; continue; }
				if (quote) {
					if (c == quote) quote = 0;
					continue;
				}
				if (c == '\'' || c == '"')							quote = c;
				else if (c == '$' && (text[i + 1] == '{' || text[i + 1] == '(')) {
					depth++;
					i++;
				}
				else if (depth && (c == '}' || c == ')'))			depth--;
				else if (depth && c == '(')							depth++;
				else if (!depth && c == '/')						return (i);
			}

			return (strlen(text));
		}

	#pragma endregion

	#pragma region "Append"

		// El reemplazo de una coincidencia: con patsub_replacement, & sin comillas es lo encontrado
		static void append_replacement(t_text *out, const t_replace *replace, const char *match, size_t match_len) {
			const t_field	*replacement = replace->replacement;
			int				active = shell.options.patsub_replacement;

			for (size_t i = 0; i < replacement->len; ++i) {
				char c = replacement->value[i];
				int quoted = (replacement->mask[i] == MASK_QUOTED);

				if (active && !quoted && c == '\\' && i + 1 < replacement->len && replacement->value[i + 1] == '&') {
					text_append_char(out, '&');
					i++;
				}
				else if (active && !quoted && c == '&')	text_append(out, match, match_len);
				else									text_append_char(out, c);
			}
		}

	#pragma endregion

	#pragma region "Longest"

		// La coincidencia más larga que empieza en el carácter start, aunque sea vacía, o -1. Un
		// patrón sin * ni extglob ocupa siempre lo mismo: solo hay un final que probar
		static long longest_match(const t_replace *replace, const t_subject *subject, size_t start) {
			long fixed = replace->pattern->fixed;
			if (fixed >= 0) {
				if ((size_t)fixed > subject->len - start) return (-1);
				if (pattern_test_range(replace->pattern, subject, start, start + fixed)) return ((long)start + fixed);
				return (-1);
			}
			for (size_t end = subject->len + 1; end-- > start; )
				if (pattern_test_range(replace->pattern, subject, start, end)) return ((long)end);
			return (-1);
		}

	#pragma endregion

	#pragma region "Suffix"

		// /%: la coincidencia que llega al final y empieza antes, aunque sea vacía
		static void replace_suffix(t_text *out, const t_replace *replace, const char *value, const t_subject *subject) {
			size_t first = 0;
			long fixed = replace->pattern->fixed;
			if (fixed >= 0 && (size_t)fixed <= subject->len) first = subject->len - fixed;
			if (fixed >= 0 && (size_t)fixed > subject->len) first = subject->len + 1;
			for (size_t start = first; start <= subject->len; ++start) {
				if (!pattern_test_range(replace->pattern, subject, start, subject->len)) continue;

				size_t at = subject->offsets[start];
				text_append(out, value, at);
				append_replacement(out, replace, value + at, strlen(value + at));
				return;
			}
			text_append(out, value, strlen(value));
		}

	#pragma endregion

	#pragma region "One"

		// Como bash: en cada posición, la coincidencia más larga. Si es vacía, el reemplazo va
		// delante del carácter, que se copia, salvo al final de una cadena que no está vacía
		static char *replace_one(const char *value, void *context) {
			const t_replace	*replace = context;
			size_t			len = strlen(value);
			t_text			out = {0};
			t_subject		subject;
			size_t			i = 0;
			int				replaced = 0;

			// Un patrón vacío con # o % pone el reemplazo al principio o al final
			if (replace->empty) {
				if (replace->anchor == '#') append_replacement(&out, replace, "", 0);
				text_append(&out, value, len);
				if (replace->anchor == '%') append_replacement(&out, replace, "", 0);
				return (text_take(&out));
			}

			if (subject_init(&subject, value, len)) return (lex_strdup(value));
			const size_t *at = subject.offsets;
			if (replace->anchor == '%') {
				replace_suffix(&out, replace, value, &subject);
				subject_free(&subject);
				return (text_take(&out));
			}
			if (!subject.len && longest_match(replace, &subject, 0) == 0) append_replacement(&out, replace, "", 0);

			while (i < subject.len) {
				long end = -1;
				if (!replaced || replace->all) end = longest_match(replace, &subject, i);
				if (end >= (long)i) {
					append_replacement(&out, replace, value + at[i], at[end] - at[i]);
					replaced = 1;
					if (end > (long)i) {
						i = end;
						continue;
					}
				}
				else if (replace->anchor == '#') break;

				text_append(&out, value + at[i], at[i + 1] - at[i]);
				i++;
			}
			text_append(&out, value + at[i], len - at[i]);

			subject_free(&subject);
			return (text_take(&out));
		}

	#pragma endregion

	#pragma region "Replace"

		// /, //, /# y /%: el patrón hasta la / siguiente y el reemplazo, que puede faltar
		static int operator_replace(t_value *value, const char *op) {
			t_replace	replace = {0};
			const char	*text = op + 1;

			if (text[0] == '/')							replace.all = 1;
			else if (text[0] == '#' || text[0] == '%')	replace.anchor = text[0];
			if (replace.all || replace.anchor) text++;

			size_t separator = find_separator(text);
			char *expanded = expand_text_pattern(text, separator);
			if (!expanded) return (-1);
			replace.empty = !expanded[0];
			t_pattern *pattern = operator_pattern(expanded, 1);
			free(expanded);
			if (!pattern) return (-1);

			const char	*replacement = "";
			t_cleanup	cleanup;
			if (text[separator] == '/') replacement = text + separator + 1;
			expansion_hold(&cleanup, release_pattern, &pattern);
			replace.replacement = expand_text_field(replacement, strlen(replacement));
			cleanup_pop(&cleanup);
			if (!replace.replacement) return (pattern_free(pattern), -1);

			replace.pattern = pattern;
			int result = value_map(value, replace_one, &replace);
			pattern_free(pattern);
			field_free(replace.replacement);
			return (result);
		}

	#pragma endregion

#pragma endregion

#pragma region "Case"

	typedef struct s_case {
		const t_pattern	*pattern;		// NULL: cualquier carácter
		char			operator;		// '^', ',' o '~'
		int				all;
	} t_case;

	// ^ y ^^ pasan a mayúsculas el primer carácter o todos los que coinciden con el patrón; , y ,,
	// a minúsculas, y ~ y ~~, que bash tiene sin documentar, cambian unas por otras
	static char *case_one(const char *value, void *context) {
		const t_case	*change = context;
		mbstate_t		state = {0};
		size_t			len = strlen(value);
		t_text			out = {0};

		for (size_t i = 0; i < len; ) {
			wchar_t	wide = 0;
			size_t	size = mbrtowc(&wide, value + i, len - i, &state);

			if (size == (size_t)-1 || size == (size_t)-2 || size == 0) {
				memset(&state, 0, sizeof(state));
				text_append_char(&out, value[i++]);
				continue;
			}

			int convert = (change->all || i == 0);
			if (convert && change->pattern) {
				convert = pattern_test(change->pattern, value + i, size);
			}
			if (convert) {
				char		converted[MB_LEN_MAX];
				mbstate_t	out_state = {0};
				wint_t		changed = towlower(wide);
				if (change->operator == '^' || (change->operator == '~' && !iswupper(wide))) changed = towupper(wide);

				size_t written = wcrtomb(converted, (wchar_t)changed, &out_state);
				if (written != (size_t)-1) text_append(&out, converted, written);
				else text_append(&out, value + i, size);
			}
			else text_append(&out, value + i, size);
			i += size;
		}

		return (text_take(&out));
	}

	static int operator_case(t_value *value, const char *op) {
		t_case	change = {0};
		size_t	skip = 1;

		change.operator = op[0];
		if (op[1] == op[0]) {
			change.all = 1;
			skip = 2;
		}

		t_pattern *pattern = NULL;
		if (op[skip]) {
			pattern = operator_pattern_text(op + skip, strlen(op + skip), 0);
			if (!pattern) return (-1);
		}

		change.pattern = pattern;
		int result = value_map(value, case_one, &change);
		pattern_free(pattern);
		return (result);
	}

#pragma endregion

#pragma region "Substring"

	#pragma region "Split"

		// El : que separa el desplazamiento de la longitud, fuera de paréntesis y expansiones
		static size_t find_colon(const char *text) {
			int depth = 0;

			for (size_t i = 0; text[i]; ++i) {
				if (text[i] == '(' || text[i] == '[' || text[i] == '{')			depth++;
				else if (text[i] == ')' || text[i] == ']' || text[i] == '}')	depth--;
				else if (!depth && text[i] == ':')								return (i);
			}
			return (strlen(text));
		}

		// Un número de la subcadena: una expresión aritmética, con el nombre del parámetro delante
		// de los errores, como bash. Devuelve -1 con el error avisado
		static int substring_number(const char *name, const char *text, size_t len, long *number) {
			int failed = arith_expand(text, len, name, number);

			if (failed > 0) arith_discard();
			return ((failed) ? -1 : 0);
		}

		static int substring_negative(long length) {
			error_print("%ld: substring expression < 0", length);
			expansion_discard();
			return (-1);
		}

	#pragma endregion

	#pragma region "Scalar"

		// Los caracteres [offset, offset + length) de una cadena
		static char *substring_scalar(const char *value, long offset, long length, int has_length) {
			size_t	len = strlen(value);
			long	chars = 0;

			for (size_t i = 0; i < len; i = next_boundary(value, i, len)) chars++;
			if (offset < 0) offset += chars;
			if (offset < 0 || offset > chars) return (lex_strdup(""));

			long end = chars;
			if (has_length && length < 0) end = chars + length;
			else if (has_length && offset + length < chars) end = offset + length;
			if (end < offset) return (NULL);

			size_t start_byte = 0;
			size_t end_byte = 0;
			long index = 0;
			for (size_t i = 0; i <= len; ++index) {
				if (index == offset) start_byte = i;
				if (index == end) {
					end_byte = i;
					break;
				}
				if (i == len) break;
				i = next_boundary(value, i, len);
			}
			return (strndup(value + start_byte, end_byte - start_byte));
		}

	#pragma endregion

	#pragma region "List"

		// a[@]:desplazamiento:longitud en un array indexado cuenta por índices, como en bash: los
		// elementos desde el índice desplazamiento, y uno negativo cuenta desde el mayor más uno
		static int substring_indexed(t_value *value, const char *name, long offset, long length, int has_length) {
			t_var *var = variable_get(shell.env, name, 1);
			if (!var || !(var->flags & VAR_ARRAY)) return (0);

			t_value keys = {0};
			parameter_array_values(name, &keys, 1);
			if (keys.count != value->count) return (value_free(&keys), 0);

			t_value result = {0};
			result.list = 1;
			result.star = value->star;
			if (offset < 0 && keys.count) offset += atol(keys.items[keys.count - 1]) + 1;

			for (int i = 0; offset >= 0 && i < keys.count; ++i) {
				if (atol(keys.items[i]) < offset) continue;
				if (has_length && result.count >= length) break;
				value_add(&result, value->items[i]);
			}

			result.set = (result.count > 0);
			value_free(&keys);
			value_free(value);
			*value = result;
			return (1);
		}

		// Los elementos [offset, offset + length). En $@ el 0 es $0
		static void substring_list(t_value *value, const char *name, long offset, long length, int has_length) {
			t_value result = {0};

			result.list = 1;
			result.star = value->star;
			int positional = (!strcmp(name, "@") || !strcmp(name, "*"));
			if (!positional && substring_indexed(value, name, offset, length, has_length)) return;
			long total = value->count + positional;

			if (offset < 0) offset += total;
			if (offset >= 0 && offset < total) {
				long end = total;
				if (has_length && offset + length < total) end = offset + length;
				for (long i = offset; i < end; ++i) {
					if (positional && i == 0)	value_add(&result, shell.env->argv0);
					else						value_add(&result, value->items[i - positional]);
				}
			}

			result.set = (result.count > 0);
			value_free(value);
			*value = result;
		}

	#pragma endregion

	#pragma region "Substring"

		// :desplazamiento y :desplazamiento:longitud
		static int operator_substring(t_value *value, const char *name, const char *text) {
			size_t	colon = find_colon(text);
			long	offset = 0;
			long	length = 0;
			int		has_length = (text[colon] == ':');

			if (substring_number(name, text, colon, &offset)) return (-1);
			if (has_length && substring_number(name, text + colon + 1, strlen(text + colon + 1), &length)) return (-1);

			if (value->list) {
				if (has_length && length < 0) return (substring_negative(length));
				substring_list(value, name, offset, length, has_length);
				return (0);
			}
			if (!value->count) return (0);

			char *result = substring_scalar(value->items[0], offset, length, has_length);
			if (!result) return (substring_negative(length));
			free(value->items[0]);
			value->items[0] = result;
			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Operator"

	// Aplica el operador de ${...} y añade el resultado al expansor. Devuelve -1 si falla
	int parameter_operator(t_expander *exp, const t_part *part, t_value *value, const char *name, const char *subscript, const char *op) {
		int quoted = (part->quote != QUOTE_NONE);
		int result = 0;

		if (!op[0]) return (value_emit(exp, value, quoted), 0);

		if (op[0] == ':' && op[1] && strchr("-=?+", op[1]))	return (operator_default(exp, value, name, subscript, op, quoted));
		if (strchr("-=?+", op[0]))							return (operator_default(exp, value, name, subscript, op, quoted));

		if (op[0] == ':')							result = operator_substring(value, name, op + 1);
		else if (op[0] == '#' || op[0] == '%')		result = operator_remove(value, op);
		else if (op[0] == '/')						result = operator_replace(value, op);
		else if (op[0] == '^' || op[0] == ',' || op[0] == '~')	result = operator_case(value, op);
		else if (op[0] == '@' && op[1] && !op[2] && strchr("QEPAaUuLKk", op[1])) result = transform_apply(value, name, subscript, op[1]);
		else {
			error_print("${%.*s}: bad substitution", (int)part->len, part->value);
			expansion_discard();
			return (-1);
		}

		if (result) return (-1);
		value_emit(exp, value, quoted);
		return (0);
	}

#pragma endregion
