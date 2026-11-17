#pragma region "Includes"

	#include "expansion/expansion.h"
	#include "expansion/pattern.h"
	#include "internal/shell.h"
	#include "executor/jobs.h"
	#include "utils/utils.h"

	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

// Motor de las expansiones. Una palabra se expande a una lista de campos, cada uno con una
// máscara que dice de dónde sale cada byte (t_mask). La división en palabras se hace a la vez
// que se añade el texto expandido sin comillas, y las comillas ya no están en el texto: el
// lexer las quitó y su efecto queda en la máscara

#pragma region "Errors"

	// Código de la última expansión que ha fallado
	static int g_status;

	int expansion_status(void) {
		return (g_status);
	}

	// Un error que descarta la orden, como ${a b}: bad substitution. eval, . y -c siguen con la
	// orden siguiente, como en bash
	void expansion_discard(void) {
		g_status = 1;
		shell.discard = DISCARD_COMMAND;
	}

	// Una asignación de ${x:=v} que falla sobre una variable que no la admite (de solo lectura):
	// descarta la orden con 2, como el EX_BADUSAGE de bash. Si recoge el descarte texto
	// ejecutado aparte (-c, eval, ., $( )), queda 1, como en bash
	void expansion_discard_assign(void) {
		g_status = 1;
		if (!shell.discard_in_text) g_status = 2;
		shell.discard = DISCARD_ASSIGN;
	}

	// La expansión se corta sin error propio, como cuando Ctrl+C mata una sustitución de
	// comandos: la orden no se ejecuta y su código es status
	void expansion_abort(int status) {
		g_status = status;
	}

	// ${x?} y set -u: un shell no interactivo termina, con 1, salvo bash -c, que sale con 127.
	// El interactivo abandona la línea
	void expansion_fatal(void) {
		g_status = 1;
		if (shell.interactive && !shell.is_child) {
			shell.discard = DISCARD_TOP;
			return;
		}

		shell.exit = 1;
		if (shell.mode == MD_ARGUMENT && !shell.is_child) g_status = 127;
	}

	// Como expansion_fatal, pero bash -c también sale con 1: ${#a[@]} de un array sin valor
	void expansion_fatal_failure(void) {
		expansion_fatal();
		g_status = 1;
	}

#pragma endregion

#pragma region "Fields"

	#pragma region "Free"

		void field_free(t_field *field) {
			while (field) {
				t_field *next = field->next;
				free(field->value);
				free(field->mask);
				free(field);
				field = next;
			}
		}

	#pragma endregion

	#pragma region "Pattern"

		// El campo como patrón (pattern.c): lo que va entre comillas se escapa para que sea literal.
		// Una barra que sale de una expansión sin comillas sigue escapando, como en bash
		char *field_pattern(const t_field *field) {
			t_text out = {0};

			for (size_t i = 0; field && i < field->len; ++i) {
				char c = field->value[i];
				if (field->mask[i] == MASK_QUOTED && c && strchr("*?[]\\!@+()|^-", c)) text_append_char(&out, '\\');
				text_append_char(&out, c);
			}

			return (text_take(&out));
		}

	#pragma endregion

#pragma endregion

#pragma region "Expander"

	#pragma region "Init"

		// Un hijo de una sustitución sale desde dentro de una expansión, con lo que el padre tenía
		// a medias en el heap: todo eso se apunta en la pila de limpieza mientras vive
		static void release_contents(t_expander *exp) {
			field_free(exp->head);
			text_free(&exp->value);
			text_free(&exp->mask);
			exp->head = NULL;
			exp->tail = &exp->head;
		}

		static void release_expander(void *data) {
			release_contents(data);
		}

		void expander_init(t_expander *exp, int flags) {
			memset(exp, 0, sizeof(t_expander));
			exp->tail = &exp->head;
			exp->flags = flags;
			cleanup_push(&exp->cleanup, release_expander, exp);
		}

		void expander_free(t_expander *exp) {
			cleanup_pop(&exp->cleanup);
			release_contents(exp);
		}

		void expansion_hold(t_cleanup *node, void (*release)(void *data), void *data) {
			cleanup_push(node, release, data);
		}

		void release_fields(void *data) {
			t_field **fields = data;

			field_free(*fields);
			*fields = NULL;
		}

		void release_parts(void *data) {
			t_part **parts = data;

			part_free(*parts);
			*parts = NULL;
		}

		static void release_text_data(void *data) {
			text_free(data);
		}

		void release_string(void *data) {
			char **text = data;

			free(*text);
			*text = NULL;
		}

	#pragma endregion

	#pragma region "Close"

		// Termina el campo en curso, aunque esté vacío
		void expander_close(t_expander *exp) {
			t_field *field = lex_alloc(sizeof(t_field));

			field->len = exp->value.len;
			field->value = text_take(&exp->value);
			field->mask = text_take(&exp->mask);
			field->next = NULL;
			*exp->tail = field;
			exp->tail = &field->next;

			exp->have = 0;
			exp->after_white = 0;
		}

	#pragma endregion

	#pragma region "Finish"

		// Devuelve los campos y deja el expansor vacío
		t_field *expander_finish(t_expander *exp) {
			if (exp->have || exp->value.len) expander_close(exp);

			t_field *fields = exp->head;
			exp->head = NULL;
			expander_free(exp);
			return (fields);
		}

	#pragma endregion

	#pragma region "Append Byte"

		// Un tramo con la misma máscara, de una vez: un valor de cientos de megas no da dos
		// llamadas por byte
		static void append_run(t_expander *exp, const char *value, size_t len, t_mask mask) {
			if (!len) return;

			text_append(&exp->value, value, len);
			text_append_repeat(&exp->mask, (char)mask, len);
			exp->have = 1;
			exp->after_white = 0;
		}

	#pragma endregion

	#pragma region "Split"

		// IFS sin definir es espacio, tabulador y salto de línea; vacío, no divide
		static const char *ifs_value(void) {
			const char *ifs = variable_scalar_get(shell.env, "IFS");

			if (!ifs) return (" \t\n");
			return (ifs);
		}

		// División en palabras de POSIX mientras se añade: los blancos de IFS seguidos son un solo
		// separador y no crean campos vacíos al principio ni al final; cualquier otro carácter de IFS
		// separa siempre, también un campo vacío, y se une a los blancos que lo rodean
		static void append_split(t_expander *exp, const char *value, size_t len) {
			// Los caracteres de IFS en una tabla: un valor largo no hace un strchr por byte. El
			// byte nulo nunca separa
			unsigned char separates[256] = {0};
			for (const char *ifs = ifs_value(); *ifs; ++ifs) separates[(unsigned char)*ifs] = 1;
			separates[0] = 0;

			for (size_t i = 0; i < len; ++i) {
				unsigned char c = (unsigned char)value[i];

				if (!separates[c]) {
					size_t end = i + 1;
					while (end < len && !separates[(unsigned char)value[end]]) end++;
					append_run(exp, value + i, end - i, MASK_EXPANDED);
					i = end - 1;
					continue;
				}

				if (c == ' ' || c == '\t' || c == '\n') {
					if (exp->have) {
						expander_close(exp);
						exp->after_white = 1;
					}
					continue;
				}

				if (exp->after_white)	exp->after_white = 0;
				else					expander_close(exp);
			}
		}

	#pragma endregion

	#pragma region "Append"

		// Añade texto al campo en curso. Lo entrecomillado cuenta aunque esté vacío: "" es un campo
		void expander_append(t_expander *exp, const char *value, size_t len, t_mask mask) {
			if (mask == MASK_EXPANDED && (exp->flags & EXPAND_SPLIT)) {
				append_split(exp, value, len);
				return;
			}

			if (mask == MASK_QUOTED) {
				exp->have = 1;
				exp->after_white = 0;
			}
			append_run(exp, value, len, mask);
		}

	#pragma endregion

#pragma endregion

#pragma region "Tilde"

	#pragma region "Prefix"

		// Una tilde en start: el prefijo llega hasta la primera / o :, como en bash. Si llega al
		// final del literal y la palabra sigue, el prefijo tiene algo entrecomillado o una
		// expansión y no se expande, como ~"user" o ~$USER. Devuelve los bytes usados, o 0
		static size_t tilde_try(t_expander *exp, const t_part *part, size_t start) {
			size_t end = start + 1;

			while (end < part->len && part->value[end] != '/' && part->value[end] != ':') end++;
			if (end == part->len && part->next) return (0);

			char *value = tilde_value(part->value + start + 1, end - start - 1);
			if (!value) return (0);

			expander_append(exp, value, strlen(value), MASK_QUOTED);
			free(value);
			return (end - start);
		}

	#pragma endregion

	#pragma region "Literal"

		// Un literal sin comillas, con la tilde al principio de la palabra y, en una asignación,
		// detrás del primer = y de cada :
		static void append_literal(t_expander *exp, const t_part *part, int word_start, int *equal_seen) {
			int assign = (exp->flags & EXPAND_ASSIGN) != 0;
			int tilde = (exp->flags & (EXPAND_TILDE | EXPAND_ASSIGN)) != 0;

			for (size_t i = 0; i < part->len; ++i) {
				char	c = part->value[i];
				int		position = (i == 0 && word_start);

				if (assign && i > 0 && part->value[i - 1] == ':' && *equal_seen) position = 1;
				if (assign && i > 0 && part->value[i - 1] == '=' && !*equal_seen) {
					position = 1;
					*equal_seen = 1;
				}

				if (tilde && position && c == '~') {
					size_t used = tilde_try(exp, part, i);
					if (used) {
						i += used - 1;
						continue;
					}
				}
				if (exp->literal == MASK_EXPANDED)	expander_append(exp, &c, 1, MASK_EXPANDED);
				else								append_run(exp, &c, 1, MASK_LITERAL);
			}
			if (assign && memchr(part->value, '=', part->len)) *equal_seen = 1;
		}

	#pragma endregion

#pragma endregion

#pragma region "Word"

	// Texto de la palabra que se está expandiendo, para el mensaje de un $(...) sin cerrar: bash
	// muestra la palabra entera, con lo que la rodea, y de una asignación solo el valor
	static const char *g_word;

	static const char *word_enter(const t_word *word, int flags) {
		const char *outer_word = g_word;

		g_word = word->text;
		if (!g_word || !(flags & EXPAND_ASSIGN) || !(word->flags & TOKEN_FLAG_ASSIGNMENT)) return (outer_word);
		int equals = lex_assignment_end(g_word);
		if (equals >= 0) g_word += equals + 1;
		return (outer_word);
	}

#pragma endregion

#pragma region "Parts"

	#pragma region "Substitutions"

		// bash: line 1: bad substitution: no closing `)' in $((echo a #); echo b), con la palabra
		static int unclosed_substitution(const t_part *part) {
			if (g_word)	error_print("bad substitution: no closing `)' in %s", g_word);
			else		error_print("bad substitution: no closing `)' in $(%s)", part->value);
			expansion_discard();
			return (-1);
		}

		// $(...) y `...`: la salida, que se divide en palabras si no va entre comillas. Los cuerpos
		// de sus heredocs sin salto de línea dentro, $(cat <<EOF), van detrás del texto
		static int append_command(t_expander *exp, const t_part *part) {
			if (part->dparen && lex_substitution_unclosed(part->value)) return (unclosed_substitution(part));

			char *text = part->value;
			if (part->bodies && part->bodies->text.len) {
				text = ft_strjoin(part->value, "\n", J_FREE_NONE);
				if (text) text = ft_strjoin(text, part->bodies->text.value, J_FREE_VAL_1);
				if (!text) return (expansion_discard(), -1);
			}

			// bash vuelve a analizar el texto de $(...) al expandirlo (xparse_dolparen), y su
			// shell_getc avisa de los trabajos antes del fork; con `...` no. En modo interactivo,
			// shell_getc solo avisa antes del prompt
			if (part->type == PART_COMMAND && shell.mode != MD_INTERACTIVE) jobs_notify_point();

			t_cleanup	cleanup;
			char		*joined = NULL;
			if (text != part->value) joined = text;
			expansion_hold(&cleanup, release_string, &joined);
			char *output = command_substitute(text);
			cleanup_pop(&cleanup);
			free(joined);
			if (!output) return (-1);

			t_mask mask = MASK_EXPANDED;
			if (part->quote != QUOTE_NONE) mask = MASK_QUOTED;
			expander_append(exp, output, strlen(output), mask);
			free(output);
			return (0);
		}

		// <(...) y >(...): la ruta del descriptor, /dev/fd/N
		static int append_process(t_expander *exp, const t_part *part) {
			// Como $(...): bash analiza el texto otra vez y avisa de los trabajos antes del fork
			if (shell.mode != MD_INTERACTIVE) jobs_notify_point();
			char *path = process_substitute(part->value, part->type == PART_PROCESS_OUT);
			if (!path) return (-1);

			expander_append(exp, path, strlen(path), MASK_QUOTED);
			free(path);
			return (0);
		}

	#pragma endregion

	#pragma region "Arithmetic"

		// $(( )) y $[ ]: el texto se expande como entre comillas dobles y se evalúa. Un error
		// descarta la orden, y en modo POSIX termina un shell no interactivo, como en bash. El
		// número se divide en palabras si no va entre comillas, como cualquier expansión
		static int append_arithmetic(t_expander *exp, const t_part *part) {
			long	value = 0;
			int		failed = arith_expand(part->value, part->len, NULL, &value);

			if (failed > 0) {
				if (shell.options.posix && !shell.interactive && !shell.exit)	expansion_fatal();
				else																	arith_discard();
			}
			if (failed) return (-1);

			char number[32];
			snprintf(number, sizeof(number), "%ld", value);
			expander_append(exp, number, strlen(number), (part->quote != QUOTE_NONE) ? MASK_QUOTED : MASK_EXPANDED);
			return (0);
		}

	#pragma endregion

	#pragma region "Expand"

		// Expande los segmentos en el expansor. word_start: el primero es el principio de una
		// palabra, para la tilde. Devuelve -1 si una expansión falla (ya avisada)
		int expand_parts(t_expander *exp, const t_part *parts, int word_start) {
			int equal_seen = 0;

			for (const t_part *part = parts; part; part = part->next) {
				int first = (part == parts && word_start);

				switch (part->type) {
					case PART_LITERAL:
						if (part->quote != QUOTE_NONE)	expander_append(exp, part->value, part->len, MASK_QUOTED);
						else							append_literal(exp, part, first, &equal_seen);
						break;
					case PART_PARAMETER:
					case PART_BRACE:
						if (parameter_expand(exp, part)) return (-1);
						break;
					case PART_ARITHMETIC:
						if (append_arithmetic(exp, part)) return (-1);
						break;
					case PART_COMMAND:
					case PART_BACKTICK:
						if (append_command(exp, part)) return (-1);
						break;
					case PART_PROCESS_IN:
					case PART_PROCESS_OUT:
						if (append_process(exp, part)) return (-1);
						break;
				}
			}

			return (0);
		}

	#pragma endregion

	#pragma region "Word"

		// Cada palabra que sale de las llaves es una palabra aparte: sus campos no se unen
		static int brace_word(void *data, const t_part *parts) {
			t_expander *exp = data;

			if (expand_parts(exp, parts, 1)) return (-1);
			if (exp->have) expander_close(exp);
			return (0);
		}

		// Expande una palabra. Con EXPAND_BRACE, antes las llaves. Devuelve -1 si falla
		static int expand_word(const t_word *word, int flags, t_field **fields) {
			t_expander exp;

			*fields = NULL;
			expander_init(&exp, flags);
			const char *outer_word = word_enter(word, flags);
			int failed = 0;
			if (flags & EXPAND_BRACE)	failed = brace_expand(word->parts, brace_word, &exp);
			else						failed = expand_parts(&exp, word->parts, 1);
			g_word = outer_word;
			if (failed) {
				expander_free(&exp);
				return (-1);
			}

			*fields = expander_finish(&exp);
			return (0);
		}

	#pragma endregion

	#pragma region "Join"

		// Los campos unidos con un espacio, para los contextos de un solo campo
		static char *fields_join(t_field *fields) {
			t_text out = {0};

			for (t_field *field = fields; field; field = field->next) {
				if (field != fields) text_append_char(&out, ' ');
				text_append(&out, field->value, field->len);
			}

			return (text_take(&out));
		}

	#pragma endregion

#pragma endregion

#pragma region "Text"

	#pragma region "Segments"

		// Devuelve -1 si el texto no se puede analizar, con el error avisado
		static int text_segments(const char *text, size_t len, t_segment_mode mode, t_part **parts) {
			int error = 0;

			*parts = lex_segments(text, len, mode, &error);
			if (!error) return (0);

			error_print("%.*s: bad substitution", (int)len, text);
			expansion_discard();
			return (-1);
		}

	#pragma endregion

	#pragma region "Field"

		// Un texto analizado como palabra y expandido a un solo campo, con su máscara: el patrón
		// de ${x#p} y el reemplazo de ${x/p/r}, donde & sin comillas es lo encontrado
		t_field *expand_text_field(const char *text, size_t len) {
			t_expander exp;

			t_part *parts = NULL;
			if (text_segments(text, len, SEGMENT_WORD, &parts)) return (NULL);

			t_cleanup cleanup;
			expansion_hold(&cleanup, release_parts, &parts);
			expander_init(&exp, EXPAND_SINGLE);
			int failed = expand_parts(&exp, parts, 0);
			cleanup_pop(&cleanup);
			part_free(parts);
			if (failed) {
				expander_free(&exp);
				return (NULL);
			}

			expander_append(&exp, "", 0, MASK_QUOTED);
			return (expander_finish(&exp));
		}

	#pragma endregion

	#pragma region "String"

		// Un texto analizado en un contexto y expandido a una cadena, sin división en palabras
		char *expand_text(const char *text, size_t len, t_segment_mode mode, int tilde) {
			t_expander exp;

			t_part *parts = NULL;
			if (text_segments(text, len, mode, &parts)) return (NULL);

			int flags = EXPAND_SINGLE;
			if (tilde) flags |= EXPAND_TILDE;
			t_cleanup cleanup;
			expansion_hold(&cleanup, release_parts, &parts);
			expander_init(&exp, flags);
			int failed = expand_parts(&exp, parts, 1);
			cleanup_pop(&cleanup);
			part_free(parts);
			if (failed) {
				expander_free(&exp);
				return (NULL);
			}

			t_field *fields = expander_finish(&exp);
			char *value = fields_join(fields);
			field_free(fields);
			return (value);
		}

	#pragma endregion

	#pragma region "Split"

		// Un texto analizado como palabra y expandido con tilde y división en campos, pero sin
		// llaves ni rutas, como expand_words_shellexp de bash: las palabras de compgen -W
		t_field *expand_text_split(const char *text, size_t len) {
			t_expander exp;

			t_part *parts = NULL;
			if (text_segments(text, len, SEGMENT_WORD, &parts)) return (NULL);

			t_cleanup cleanup;
			expansion_hold(&cleanup, release_parts, &parts);
			expander_init(&exp, EXPAND_SPLIT | EXPAND_TILDE);
			int failed = expand_parts(&exp, parts, 1);
			cleanup_pop(&cleanup);
			part_free(parts);
			if (failed) {
				expander_free(&exp);
				return (NULL);
			}

			return (expander_finish(&exp));
		}

	#pragma endregion

	#pragma region "Pattern"

		// El patrón de ${x#patrón} y compañía: con comillas o sin ellas fuera, lo
		// entrecomillado dentro es literal ("${x#'*'}" quita un asterisco)
		char *expand_text_pattern(const char *text, size_t len) {
			t_field *field = expand_text_field(text, len);
			if (!field) return (NULL);

			char *pattern = field_pattern(field);
			field_free(field);
			return (pattern);
		}

	#pragma endregion

#pragma endregion

#pragma region "Pathnames"

	#pragma region "Field"

		// Un campo de cada ruta, todo literal
		static t_field *paths_fields(char **paths, int count) {
			t_field	*head = NULL;
			t_field	**tail = &head;

			for (int i = 0; i < count; ++i) {
				t_field *field = lex_alloc(sizeof(t_field));
				field->value = paths[i];
				field->len = strlen(paths[i]);
				field->mask = lex_alloc(field->len + 1);
				memset(field->mask, MASK_QUOTED, field->len);
				field->mask[field->len] = '\0';
				field->next = NULL;
				*tail = field;
				tail = &field->next;
			}
			free(paths);
			return (head);
		}

	#pragma endregion

	#pragma region "Glob"

		// Si el campo tiene algún carácter especial sin comillas. Si no, no hace falta construir el
		// patrón para saber que no lo es: un valor largo sin comodines no se copia byte a byte. Los
		// candidatos se buscan con strpbrk, y el patrón decide después (un [ necesita su ])
		static int field_may_glob(const t_field *field, int extglob) {
			const char *special = "*?[";
			if (extglob) special = "*?[+@!";

			const char *end = field->value + field->len;
			for (const char *found = strpbrk(field->value, special); found && found < end; found = strpbrk(found + 1, special)) {
				if (field->mask[found - field->value] == MASK_QUOTED) continue;
				if (*found == '*' || *found == '?' || *found == '[' || found[1] == '(') return (1);
			}
			return (0);
		}

		// Las rutas de un campo con caracteres especiales sin comillas. Devuelve 0 si no lo es
		// (el campo se queda) y si no, el número de rutas, que pueden ser ninguna
		static int field_glob(const t_field *field, t_field **paths) {
			*paths = NULL;
			if (shell.options.noglob) return (0);

			if (!field_may_glob(field, shell.options.extglob)) return (0);
			char *pattern = field_pattern(field);
			if (!pattern) return (0);
			if (!pattern_has_magic(pattern, shell.options.extglob)) {
				free(pattern);
				return (0);
			}

			int		count = 0;
			char	**found = glob_paths(pattern, &count);
			free(pattern);
			if (found) *paths = paths_fields(found, count);
			return (count + 1);
		}

		// failglob: el error de bash, que descarta la orden
		static void glob_failed(const t_field *field) {
			error_print("no match: %s", field->value);
			expansion_discard();
		}

	#pragma endregion

	#pragma region "Fields"

		// Expansión de rutas sobre los campos ya divididos. Sin coincidencias, el campo se queda
		// como está, desaparece con nullglob o es un error con failglob. Devuelve -1 si falla
		static int glob_fields(t_field **fields) {
			t_field **link = fields;

			while (*link) {
				t_field	*field = *link;
				t_field	*paths = NULL;
				int		found = field_glob(field, &paths);

				if (!found || (found == 1 && !shell.options.failglob && !shell.options.nullglob)) {
					link = &field->next;
					continue;
				}
				if (found == 1 && shell.options.failglob) {
					glob_failed(field);
					return (-1);
				}

				t_field *next = field->next;
				field->next = NULL;
				field_free(field);
				*link = paths;
				while (*link) link = &(*link)->next;
				*link = next;
			}

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Contexts"

	#pragma region "Compound Field"

		// nombre=(...) como argumento de declare y compañía: un solo campo con su texto.
		// Devuelve -1 si falla
		static int compound_field(const t_word *word, t_field **fields) {
			char *text = expand_compound(word);
			if (!text) return (-1);

			t_field *field = lex_alloc(sizeof(t_field));
			field->len = strlen(text);
			field->value = text;
			field->mask = lex_alloc(field->len + 1);
			memset(field->mask, MASK_QUOTED, field->len);
			field->mask[field->len] = '\0';
			field->next = NULL;
			*fields = field;
			return (0);
		}

	#pragma endregion

	#pragma region "Argv"

		// Las palabras de un comando: tilde, parámetros, división en palabras y rutas. Fuera del modo
		// POSIX, una palabra con forma de asignación lleva la tilde detrás de = y de :, como
		// en bash: echo a=~ escribe el directorio personal
		char **expand_argv(const t_word *words, int *argc) {
			t_field		*all = NULL;
			t_field		**tail = &all;
			int			count = 0;
			t_cleanup	cleanup;

			// Las opciones -a, -A y -g de una orden de declaración, para sus nombre=(...)
			int declaration = 0, array = 0, associative = 0, global = 0;

			*argc = 0;
			expansion_hold(&cleanup, release_fields, &all);
			for (const t_word *word = words; word; word = word->next) {
				int flags = EXPAND_SPLIT | EXPAND_TILDE | EXPAND_BRACE;
				if (!shell.options.posix && lex_assignment_end(word->text) > 0) flags |= EXPAND_ASSIGN;

				if (declaration && word->text[0] == '-') {
					if (strchr(word->text + 1, 'A'))		associative = 1;
					else if (strchr(word->text + 1, 'a'))	array = 1;
					if (strchr(word->text + 1, 'g'))		global = 1;
				}

				t_field	*fields = NULL;
				int		failed = 0;
				if ((word->flags & TOKEN_FLAG_ARRAY) && declaration && declare_compound_check(all->value, word->text, array || associative, associative, global)) {
					expansion_discard();
					failed = 1;
				}
				else if (word->flags & TOKEN_FLAG_ARRAY)	failed = compound_field(word, &fields);
				else								failed = expand_word(word, flags, &fields);
				if (!failed && !(word->flags & TOKEN_FLAG_ARRAY)) failed = glob_fields(&fields);
				if (failed) {
					cleanup_pop(&cleanup);
					field_free(fields);
					field_free(all);
					return (NULL);
				}
				*tail = fields;
				while (*tail) {
					tail = &(*tail)->next;
					count++;
				}
				if (word == words) declaration = (all && declare_is_declaration(all->value));
			}

			cleanup_pop(&cleanup);
			char **argv = lex_alloc((count + 1) * sizeof(char *));
			int i = 0;
			for (t_field *field = all; field; field = field->next) {
				argv[i++] = field->value;
				field->value = NULL;
			}
			argv[i] = NULL;
			field_free(all);

			*argc = count;
			return (argv);
		}

	#pragma endregion

	#pragma region "String"

		// Un solo campo sin división en palabras, como la palabra de case
		char *expand_string(const t_word *word) {
			t_field *fields = NULL;

			if (expand_word(word, EXPAND_SINGLE | EXPAND_TILDE, &fields)) return (NULL);

			char *value = fields_join(fields);
			field_free(fields);
			return (value);
		}

	#pragma endregion

	#pragma region "Assignment"

		// Dónde está el = que separa nombre[índice] del valor en una asignación expandida. Los [ ] y
		// el = que cuentan son los escritos sin comillas: en a["]"]=v, el ] entre comillas es parte
		// del índice. Devuelve -1 si no se encuentra
		static long assignment_equals(const t_field *field) {
			size_t i = 0;

			while (i < field->len && field->value[i] != '[' && field->value[i] != '=' && field->value[i] != '+') i++;
			if (i < field->len && field->value[i] == '[') {
				int depth = 0;
				for (; i < field->len; ++i) {
					if (field->mask[i] != MASK_LITERAL) continue;
					if (field->value[i] == '[') depth++;
					else if (field->value[i] == ']' && --depth == 0) break;
				}
				if (i >= field->len) return (-1);
				i++;
			}
			if (i < field->len && field->value[i] == '+') i++;
			if (i < field->len && field->value[i] == '=') return ((long)i);
			return (-1);
		}

		// nombre=valor entero, con la tilde detrás del = y de cada :. Con equals, también dónde
		// está el = que separa el nombre del valor, o -1
		char *expand_assignment_at(const t_word *word, long *equals) {
			t_field *fields = NULL;

			if (equals) *equals = -1;
			if (expand_word(word, EXPAND_SINGLE | EXPAND_ASSIGN, &fields)) return (NULL);
			if (equals && fields && !fields->next) *equals = assignment_equals(fields);

			char *value = fields_join(fields);
			field_free(fields);
			return (value);
		}

		char *expand_assignment(const t_word *word) {
			return (expand_assignment_at(word, NULL));
		}

	#pragma endregion

	#pragma region "Compound"

		// Un elemento [clave]=valor o [clave]+=valor: la clave y el valor entre comillas, y los
		// corchetes sin ellas para distinguirlo de un valor que solo lo parece, como "[1]=x"
		static int compound_keyed(t_text *out, const t_word *element) {
			char *text = expand_assignment(element);
			if (!text) return (-1);

			char		*close = strstr(text, "]=");
			char		*append = strstr(text, "]+=");
			const char	*operator = "]=";
			if (!close || (append && append < close)) {
				close = append;
				operator = "]+=";
			}
			*close = '\0';

			char *key = transform_quote(text + 1);
			char *value = transform_quote(close + strlen(operator));
			text_append_char(out, '[');
			text_append(out, key, strlen(key));
			text_append(out, operator, strlen(operator));
			text_append(out, value, strlen(value));
			free(key);
			free(value);
			free(text);
			return (0);
		}

		// nombre=(...) como texto, para las asignaciones y para declare: cada elemento expandido,
		// dividido en palabras y entrecomillado otra vez, en una sola cadena
		char *expand_compound(const t_word *word) {
			t_field *prefix = NULL;
			if (expand_word(word, EXPAND_SINGLE, &prefix)) return (NULL);

			t_text		out = {0};
			t_cleanup	cleanup;
			char *name = fields_join(prefix);
			field_free(prefix);
			text_append(&out, name, strlen(name));
			free(name);
			text_append_char(&out, '(');
			expansion_hold(&cleanup, release_text_data, &out);

			for (const t_word *element = word->array; element; element = element->next) {
				t_word single = *element;
				single.next = NULL;

				if (out.value[out.len - 1] != '(') text_append_char(&out, ' ');
				const char *text = element->text;
				if (text[0] == '[' && (strstr(text, "]=") || strstr(text, "]+="))) {
					if (compound_keyed(&out, &single)) return (cleanup_pop(&cleanup), text_free(&out), NULL);
					continue;
				}

				int		count = 0;
				char	**fields = expand_argv(&single, &count);
				if (!fields) return (cleanup_pop(&cleanup), text_free(&out), NULL);
				for (int i = 0; i < count; ++i) {
					char *quoted = transform_quote(fields[i]);
					if (i) text_append_char(&out, ' ');
					text_append(&out, quoted, strlen(quoted));
					free(quoted);
				}
				array_free(fields);
				if (!count && out.value[out.len - 1] == ' ') out.len--;
			}

			cleanup_pop(&cleanup);
			text_append_char(&out, ')');
			return (text_take(&out));
		}

	#pragma endregion

	#pragma region "Target"

		// La palabra de una redirección: tiene que quedar en un solo campo. Con cero o varios es
		// una redirección ambigua, como en bash. Fuera del modo POSIX también se expanden las
		// rutas: con nullglob y sin coincidencias, es ambigua
		char *expand_target(const t_word *word, int *ambiguous) {
			t_field *fields = NULL;

			*ambiguous = 0;
			if (expand_word(word, EXPAND_SPLIT | EXPAND_TILDE | EXPAND_BRACE, &fields)) return (NULL);
			if (fields && !fields->next && !shell.options.posix) {
				t_field	*paths = NULL;
				int		found = field_glob(fields, &paths);

				if (found == 1 && shell.options.failglob) {
					glob_failed(fields);
					field_free(fields);
					return (NULL);
				}
				if (found > 1 || (found == 1 && shell.options.nullglob)) {
					field_free(fields);
					fields = paths;
				}
			}
			if (!fields || fields->next) {
				*ambiguous = 1;
				field_free(fields);
				return (lex_strdup(""));
			}

			char *value = fields->value;
			fields->value = NULL;
			field_free(fields);
			return (value);
		}

	#pragma endregion

	#pragma region "Pattern"

		// Un patrón de case: lo entrecomillado es literal y lo demás, también lo que
		// sale de un parámetro, conserva *, ? y [...]
		char *expand_pattern(const t_word *word) {
			t_expander exp;

			expander_init(&exp, EXPAND_SINGLE | EXPAND_TILDE);
			const char *outer_word = word_enter(word, 0);
			int failed = expand_parts(&exp, word->parts, 1);
			g_word = outer_word;
			if (failed) {
				expander_free(&exp);
				return (NULL);
			}
			expander_append(&exp, "", 0, MASK_QUOTED);

			t_field *field = expander_finish(&exp);
			char *pattern = field_pattern(field);
			field_free(field);
			return (pattern);
		}

	#pragma endregion

	#pragma region "Regex"

		#pragma region "Bracket"

			// Una expresión entre corchetes de la regex, desde el [ sin comillas: se copia tal cual,
			// también lo entrecomillado, como quote_string_for_globbing de bash. Un ] al principio
			// (o detrás de ^) y uno entre comillas no la cierran, ni el de [:clase:], [=x=] o [.x.].
			// Devuelve el índice del ] que la cierra, o 0 si no se cierra
			static size_t regex_bracket(const t_field *field, size_t start) {
				size_t	i = start + 1;
				char	inner = 0;

				if (i < field->len && field->value[i] == '^' && field->mask[i] != MASK_QUOTED) i++;
				if (i < field->len && field->value[i] == ']' && field->mask[i] != MASK_QUOTED) i++;
				for (; i < field->len; ++i) {
					char c = field->value[i];
					if (field->mask[i] == MASK_QUOTED) continue;
					if (inner && c == inner && i + 1 < field->len && field->value[i + 1] == ']') {
						inner = 0;
						i++;
					}
					else if (!inner && c == '[' && i + 1 < field->len && strchr(":=.", field->value[i + 1])) inner = field->value[++i];
					else if (!inner && c == ']') return (i);
				}
				return (0);
			}

		#pragma endregion

		#pragma region "Field"

			// El campo como regex de =~: lo entrecomillado que es especial en una regex extendida
			// lleva una barra delante, salvo dentro de corchetes. Lo expandido sin comillas se queda
			// como está, así una variable puede tener la regex entera
			static char *field_regex(const t_field *field) {
				t_text out = {0};

				for (size_t i = 0; field && i < field->len; ++i) {
					char c = field->value[i];
					if (c == '[' && field->mask[i] != MASK_QUOTED) {
						size_t end = regex_bracket(field, i);
						if (end) {
							text_append(&out, field->value + i, end - i + 1);
							i = end;
							continue;
						}
					}
					if (field->mask[i] == MASK_QUOTED && c && strchr(".[\\()*+?{|^$", c)) text_append_char(&out, '\\');
					text_append_char(&out, c);
				}

				return (text_take(&out));
			}

		#pragma endregion

		// La regex de la derecha de =~ en [[ ]], expandida como un patrón
		char *expand_regex(const t_word *word) {
			t_expander exp;

			expander_init(&exp, EXPAND_SINGLE | EXPAND_TILDE);
			const char *outer_word = word_enter(word, 0);
			int failed = expand_parts(&exp, word->parts, 1);
			g_word = outer_word;
			if (failed) {
				expander_free(&exp);
				return (NULL);
			}
			expander_append(&exp, "", 0, MASK_QUOTED);

			t_field *field = expander_finish(&exp);
			char *regex = field_regex(field);
			field_free(field);
			return (regex);
		}

	#pragma endregion

	#pragma region "Heredoc"

		// El cuerpo de un heredoc con el delimitador sin comillas: $, ` y la barra delante de $, `,
		// la barra y el salto de línea. Ni división en palabras ni tilde
		char *expand_heredoc(const char *body) {
			const char *outer_word = g_word;

			g_word = body;
			char *value = expand_text(body, strlen(body), SEGMENT_HEREDOC, 0);
			g_word = outer_word;
			return (value);
		}

	#pragma endregion

#pragma endregion
