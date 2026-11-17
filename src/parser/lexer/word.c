#pragma region "Includes"

	#include "parser/lexer.h"
	#include "parser/parser.h"
	#include "internal/shell.h"
	#include "internal/localization.h"
	#include "utils/utils.h"

	#include <ctype.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Word Builder"

	// Construye la lista de segmentos de una palabra. Los caracteres literales seguidos con el
	// mismo entrecomillado se juntan en un único segmento
	typedef struct s_word_builder {
		t_part		*head;
		t_part		*tail;
		int			flags;
		t_text		pending;			// literal en construcción
		t_quote		pending_quote;
		int			pending_active;
		int			has_empty;			// hubo "" o '' sin texto
		t_quote		empty_quote;
		int			keep_empty;			// el literal en curso es "" o '': se guarda aunque esté vacío
	} t_word_builder;

	#pragma region "Add Part"

		static void word_add_part(t_word_builder *word, t_part_type type, t_quote quote, t_text *content) {
			size_t	len = content->len;
			t_part	*part = lex_alloc(sizeof(t_part));

			part->type = type;
			part->quote = quote;
			part->value = text_take(content);
			part->len = len;
			part->bodies = NULL;
			part->dparen = 0;
			part->next = NULL;

			if (word->tail)	word->tail->next = part;
			else			word->head = part;
			word->tail = part;
		}

	#pragma endregion

	#pragma region "Flush"

		// Un literal vacío no se guarda, salvo unas comillas vacías: con a vacía, $a seguido de
		// comillas vacías es un campo, y también "$@" seguido de ellas sin parámetros
		static void word_flush(t_word_builder *word) {
			if (!word->pending_active) return;

			word->pending_active = 0;
			if (word->pending.len || word->keep_empty) word_add_part(word, PART_LITERAL, word->pending_quote, &word->pending);
			word->keep_empty = 0;
		}

	#pragma endregion

	#pragma region "Add Char"

		static void word_add_char(t_word_builder *word, t_quote quote, char c) {
			if (word->pending_active && word->pending_quote != quote) word_flush(word);
			word->keep_empty = 0;

			word->pending_active = 1;
			word->pending_quote = quote;
			text_append_char(&word->pending, c);
		}

		static void word_add_text(t_word_builder *word, t_quote quote, const t_text *text) {
			for (size_t i = 0; i < text->len; ++i) word_add_char(word, quote, text->value[i]);
		}

	#pragma endregion

	#pragma region "Add Empty"

		// "" y '' cuentan como palabra aunque no tengan texto. Si al final no hay ningún otro
		// segmento, la palabra se queda con un literal vacío entrecomillado
		static void word_add_empty(t_word_builder *word, t_quote quote) {
			word->has_empty = 1;
			word->empty_quote = quote;
			if (word->pending_active && word->pending_quote == quote) return;

			word_flush(word);
			word->pending_active = 1;
			word->pending_quote = quote;
		}

	#pragma endregion

	#pragma region "Close Quote"

		// Al cerrar unas comillas: si no se ha añadido nada desde que se abrieron, eran vacías
		static void word_close_quote(t_word_builder *word, const t_part *tail, size_t pending_len) {
			if (word->tail == tail && word->pending_active && !word->pending.len && !pending_len) word->keep_empty = 1;
		}

	#pragma endregion

	#pragma region "Add Expansion"

		static void word_add_expansion(t_word_builder *word, t_part_type type, t_quote quote, t_text *content) {
			word_flush(word);
			word_add_part(word, type, quote, content);
		}

	#pragma endregion

	#pragma region "Free"

		void part_free(t_part *part) {
			while (part) {
				t_part *next = part->next;
				heredoc_tail_release(part->bodies);
				free(part->value);
				free(part);
				part = next;
			}
		}

		static void builder_free(t_word_builder *word) {
			part_free(word->head);
			text_free(&word->pending);
		}

	#pragma endregion

#pragma endregion

#pragma region "Quotes"

	static int scan_dollar(t_lexer *lexer, t_word_builder *word, t_quote quote);
	static int scan_backtick(t_lexer *lexer, t_word_builder *word, t_quote quote);

	#pragma region "Single"

		static int scan_single(t_lexer *lexer, t_word_builder *word) {
			int line = lexer->line;

			lex_take(lexer);
			word->flags |= TOKEN_FLAG_QUOTED;
			word_add_empty(word, QUOTE_SINGLE);

			const t_part	*tail = word->tail;
			size_t			pending_len = word->pending.len;
			int				saved_quote = lexer->quote;

			lexer->quote = '\'';
			while (1) {
				int c = lex_peek_raw(lexer);
				if (c == LEX_END)	break;

				lex_advance(lexer);
				if (c == '\'') {
					lexer->quote = saved_quote;
					return (word_close_quote(word, tail, pending_len), 0);
				}
				word_add_char(word, QUOTE_SINGLE, c);
			}
			lexer->quote = saved_quote;
			return (lex_set_error(lexer, "unexpected EOF while looking for matching `''", line));
		}

	#pragma endregion

	#pragma region "Double"

		// Dentro de comillas dobles la barra invertida solo escapa $, `, " y \.
		// Las expansiones siguen activas y quedan marcadas como entrecomilladas
		static int scan_double_content(t_lexer *lexer, t_word_builder *word) {
			int line = lexer->line;

			lex_take(lexer);
			word->flags |= TOKEN_FLAG_QUOTED;
			word_add_empty(word, QUOTE_DOUBLE);

			const t_part	*tail = word->tail;
			size_t			pending_len = word->pending.len;
			while (1) {
				int c = lex_peek(lexer);
				int error = 0;

				if (c == LEX_END) return (lex_set_error(lexer, "unexpected EOF while looking for matching `\"'", line));
				if (c == '"') {
					lex_advance(lexer);
					word_add_empty(word, QUOTE_DOUBLE);
					word_close_quote(word, tail, pending_len);
					return (0);
				}

				if (c == '\\') {
					lex_advance(lexer);
					int next = lex_peek_raw(lexer);
					if (next == '$' || next == '`' || next == '"' || next == '\\')	word_add_char(word, QUOTE_DOUBLE, lex_advance(lexer));
					else															word_add_char(word, QUOTE_DOUBLE, '\\');
				}
				else if (c == '$')	error = scan_dollar(lexer, word, QUOTE_DOUBLE);
				else if (c == '`')	error = scan_backtick(lexer, word, QUOTE_DOUBLE);
				else				word_add_char(word, QUOTE_DOUBLE, lex_advance(lexer));

				if (error) return (-1);
			}
		}

		// Las líneas que se piden dentro de las comillas empiezan en ellas para el historial
		static int scan_double(t_lexer *lexer, t_word_builder *word) {
			int saved_quote = lexer->quote;

			lexer->quote = '"';
			int result = scan_double_content(lexer, word);
			lexer->quote = saved_quote;
			return (result);
		}

	#pragma endregion

	#pragma region "Translation"

		// $"...", como bash al leer la orden: se lee entero para saber su texto, que se traduce
		// con TEXTDOMAIN, y en la entrada se cambia por el resultado entre comillas, que se lee a
		// continuación. Así también es lo que guarda una función
		static int scan_translation(t_lexer *lexer, int in_double) {
			int				line = lexer->line;
			t_lex_mark		mark = lex_mark(lexer);
			int				recording = lexer->recording;
			t_word_builder	scratch = {0};

			lexer->recording = 1;
			lex_take(lexer);
			int failed = scan_double(lexer, &scratch);
			builder_free(&scratch);
			lexer->recording = recording;
			if (failed) return (-1);

			size_t	start = mark.record_len + 2;
			size_t	len = (lexer->record.len > start) ? lexer->record.len - start - 1 : 0;
			char	*message = ft_strndup(lexer->record.value + start, len);
			if (shell.startup.dump_strings) locale_dump(message, line);
			char	*translated = locale_translate(message);
			char	*replacement = locale_quote(translated, in_double);

			lex_replace(lexer, mark, replacement);
			free(message);
			free(translated);
			free(replacement);
			return (0);
		}

	#pragma endregion

	#pragma region "ANSI-C"

		static int scan_ansi(t_lexer *lexer, t_word_builder *word) {
			t_text	content = {0};
			int		line = lexer->line;

			lex_take(lexer);
			lex_take(lexer);
			word->flags |= TOKEN_FLAG_QUOTED;

			int saved_quote = lexer->quote;
			lexer->quote = '\'';
			int failed = scan_ansi_body(lexer, &content, line);
			lexer->quote = saved_quote;
			if (failed) return (text_free(&content), -1);

			word_add_empty(word, QUOTE_SINGLE);
			word_add_text(word, QUOTE_SINGLE, &content);
			text_free(&content);
			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Expansions"

	#pragma region "Is Name"

		static int is_name_start(int c) {
			return (c == '_' || (c > 0 && c < 128 && isalpha(c)));
		}

		static int is_name_char(int c) {
			return (c == '_' || (c > 0 && c < 128 && isalnum(c)));
		}

	#pragma endregion

	#pragma region "Construct"

		// Lee el contenido de una construcción cuya apertura ocupa open_len caracteres
		static int scan_construct(t_lexer *lexer, t_word_builder *word, int open_len, t_part_type type, t_quote quote, int (*scan_body)(t_lexer *, t_text *, int)) {
			t_text	content = {0};
			int		line = lexer->line;

			for (int i = 0; i < open_len; ++i) lex_take(lexer);

			// Dentro de $(...) y <(...) las comillas de fuera ya no cuentan para el historial
			int saved_quote = lexer->quote;
			int saved_double = lexer->double_construct;
			lexer->quote = 0;
			lexer->double_construct = (quote == QUOTE_DOUBLE);
			int failed = scan_body(lexer, &content, line);
			lexer->quote = saved_quote;
			lexer->double_construct = saved_double;

			// Los cuerpos de los heredocs sin cerrar de una sustitución van con su segmento
			t_heredoc_tail *bodies = lexer->closed_bodies;
			lexer->closed_bodies = NULL;
			if (failed) {
				heredoc_tail_release(bodies);
				return (text_free(&content), -1);
			}

			word_add_expansion(word, type, quote, &content);
			word->tail->bodies = bodies;
			return (0);
		}

	#pragma endregion

	#pragma region "Arithmetic"

		// $((...)). Si resulta no ser aritmética, se devuelve lo leído a la entrada y se vuelve
		// a leer como $( seguido de un subshell: $((echo a); (echo b)). Como en bash, entonces
		// solo se busca el ) que cierra, y el contenido no se analiza hasta ejecutarlo
		static int scan_arithmetic(t_lexer *lexer, t_word_builder *word, t_quote quote) {
			t_text		content = {0};
			t_lex_mark	mark = lex_mark(lexer);
			int			line = lexer->line;

			for (int i = 0; i < 3; ++i) lex_take(lexer);

			int result = scan_arithmetic_body(lexer, &content, line);
			if (result == 0) {
				word_add_expansion(word, PART_ARITHMETIC, quote, &content);
				return (0);
			}

			text_free(&content);
			if (result < 0) return (-1);

			lex_unread(lexer, mark);
			if (scan_construct(lexer, word, 2, PART_COMMAND, quote, scan_dparen_command_body)) return (-1);
			word->tail->dparen = 1;
			return (0);
		}

	#pragma endregion

	#pragma region "Parameter"

		// $nombre, $1 y los parámetros especiales. Un $ que no empieza nada es literal
		static int scan_parameter(t_lexer *lexer, t_word_builder *word, t_quote quote) {
			t_text	name = {0};
			int		next = lex_peek_at(lexer, 1);

			if (!is_name_start(next) && !isdigit(next) && !(next > 0 && strchr("@*#?-$!", next))) {
				word_add_char(word, quote, lex_take(lexer));
				return (0);
			}

			lex_take(lexer);
			if (is_name_start(next)) {
				while (is_name_char(lex_peek(lexer))) text_append_char(&name, lex_take(lexer));
			} else {
				text_append_char(&name, lex_take(lexer));
			}

			word_add_expansion(word, PART_PARAMETER, quote, &name);
			return (0);
		}

	#pragma endregion

	#pragma region "Dollar"

		static int scan_dollar(t_lexer *lexer, t_word_builder *word, t_quote quote) {
			int next = lex_peek_at(lexer, 1);

			if (quote == QUOTE_NONE && next == '\'') return (scan_ansi(lexer, word));
			if (quote == QUOTE_NONE && next == '"') return (scan_translation(lexer, 0));

			if (next == '(' && lex_peek_at(lexer, 2) == '(')	return (scan_arithmetic(lexer, word, quote));
			if (next == '(')									return (scan_construct(lexer, word, 2, PART_COMMAND, quote, parse_substitution));
			if (next == '{') return (scan_construct(lexer, word, 2, PART_BRACE, quote, scan_brace_body));
			if (next == '[') return (scan_construct(lexer, word, 2, PART_ARITHMETIC, quote, scan_bracket_body));

			return (scan_parameter(lexer, word, quote));
		}

	#pragma endregion

	#pragma region "Backtick"

		static int scan_backtick(t_lexer *lexer, t_word_builder *word, t_quote quote) {
			t_text	content = {0};
			int		line = lexer->line;

			lex_take(lexer);
			int saved_quote = lexer->quote;
			lexer->quote = 0;
			int failed = scan_backtick_body(lexer, &content, quote == QUOTE_DOUBLE, line);
			lexer->quote = saved_quote;
			if (failed) return (text_free(&content), -1);

			word_add_expansion(word, PART_BACKTICK, quote, &content);
			return (0);
		}

	#pragma endregion

	#pragma region "Extglob"

		// Con extglob, @(a|b) y los demás patrones forman parte de la palabra aunque lleven | o paréntesis
		static int scan_extglob(t_lexer *lexer, t_word_builder *word) {
			t_text	content = {0};
			int		line = lexer->line;

			text_append_char(&content, lex_take(lexer));
			text_append_char(&content, lex_take(lexer));
			if (scan_extglob_body(lexer, &content, line)) return (text_free(&content), -1);

			word_add_text(word, QUOTE_NONE, &content);
			text_free(&content);
			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Regex"

	// Grupo entre paréntesis del patrón de =~ en [[ ]]: es parte de la palabra, con blancos y todo
	static int scan_regex_group(t_lexer *lexer, t_word_builder *word) {
		t_text	content = {0};
		int		line = lexer->line;

		text_append_char(&content, lex_take(lexer));
		if (scan_extglob_body(lexer, &content, line)) return (text_free(&content), -1);

		word_add_text(word, QUOTE_NONE, &content);
		text_free(&content);
		return (0);
	}

#pragma endregion

#pragma region "Array"

	#pragma region "Allowed"

		// nombre=( en posición de asignación o como argumento directo de declare y compañía
		static int array_allowed(const t_lexer *lexer) {
			const t_text *record = &lexer->record;

			if (lexer->in_array || lexer->conditional || lexer->redirect_target) return (0);
			if (!lexer->command_position && !lexer->declaration) return (0);
			if (!record->len) return (0);
			return (lex_assignment_end(record->value) == (int)record->len - 1);
		}

	#pragma endregion

	#pragma region "Operator Error"

		// Un operador dentro de la lista es un error de sintaxis, que bash muestra con su línea
		static int array_operator_error(t_lexer *lexer) {
			t_text	saved = lexer->record;
			char	message[128];

			memset(&lexer->record, 0, sizeof(t_text));
			t_token *operator = lex_operator(lexer);

			snprintf(message, sizeof(message), "syntax error near unexpected token `%s'", (operator) ? operator->text : "(");
			token_free(operator);
			text_free(&lexer->record);
			lexer->record = saved;

			if (!lexer->error) lexer->error_show_line = 1;
			return (lex_set_error(lexer, message, lexer->line));
		}

	#pragma endregion

	#pragma region "Element"

		// Cada elemento es una palabra. Se lee con su propio texto, que luego se añade al de la lista
		static t_token *array_element(t_lexer *lexer) {
			t_text saved = lexer->record;

			memset(&lexer->record, 0, sizeof(t_text));
			t_token *element = lex_word(lexer);
			text_free(&lexer->record);
			lexer->record = saved;

			if (element) text_append(&lexer->record, element->text, strlen(element->text));
			return (element);
		}

	#pragma endregion

	#pragma region "Scan"

		// Como bash, la lista va dentro de la palabra: elementos separados por blancos y saltos de
		// línea, con comentarios. Los elementos quedan en elements, unidos por next
		static int scan_array(t_lexer *lexer, t_token **elements) {
			int		line = lexer->line;
			int		comments = (!lexer->interactive || shell.options.interactive_comments);
			int		result = 0;
			t_token	**tail = elements;

			lex_advance(lexer);
			lexer->in_array = 1;
			while (1) {
				int c = lex_peek(lexer);

				if (c == ' ' || c == '\t' || c == '\n') {
					lex_advance(lexer);
					continue;
				}
				if (c == '#' && comments) {
					lexer->comment_seen = 1;
					while ((c = lex_peek_raw(lexer)) != '\n' && c != LEX_END) lex_advance(lexer);
					continue;
				}
				if (c == ')') {
					lex_advance(lexer);
					break;
				}
				if (c == LEX_END) {
					result = lex_set_error(lexer, "unexpected EOF while looking for matching `)'", line);
					break;
				}
				if (lex_is_metachar(c)) {
					result = array_operator_error(lexer);
					break;
				}

				t_token *element = array_element(lexer);
				if (!element) {
					result = -1;
					break;
				}
				*tail = element;
				tail = &element->next;
			}
			lexer->in_array = 0;

			return (result);
		}

	#pragma endregion

#pragma endregion

#pragma region "Subscript"

	// El '[' de nombre[índice] en una palabra que puede ser una asignación, o el del principio de
	// un elemento de nombre=(...), como read_token_word de bash: el índice llega hasta su ']',
	// con blancos, saltos de línea y operadores dentro (a[i + 1]=x, h[un dos]=y, ([i + 1]=z)).
	// No en los patrones de case, en [[ ]] ni en el destino de una redirección
	static int subscript_opens(const t_lexer *lexer) {
		const t_text *record = &lexer->record;

		if (lexer->in_array) return (record->len == 0);
		if (!lexer->command_position || lexer->case_pattern || lexer->conditional || lexer->redirect_target) return (0);
		if (!record->len || (!isalpha((unsigned char)record->value[0]) && record->value[0] != '_')) return (0);
		for (size_t i = 1; i < record->len; ++i)
			if (!isalnum((unsigned char)record->value[i]) && record->value[i] != '_') return (0);
		return (1);
	}

#pragma endregion

#pragma region "Word"

	// Lee una palabra entera con todos sus segmentos. Termina en un metacarácter sin comillas,
	// salvo <( y >(, que son sustituciones de procesos dentro de la palabra, y los que van dentro
	// del índice de una asignación
	t_token *lex_word(t_lexer *lexer) {
		t_word_builder	word = {0};
		t_token	*elements = NULL;
		int		line = lexer->line;
		int		regex = lexer->cond_regex;
		int		subscript = 0;			// corchetes abiertos del índice de una asignación
		int		subscript_line = 0;

		// A la derecha de == en [[ ]] los patrones de extglob valen siempre, como en bash
		int		extglob = (shell.options.extglob || lexer->cond_pattern);

		while (1) {
			// Solo se mira el carácter siguiente cuando hace falta: mirar más allá del '\n' final
			// pediría otra línea al usuario
			int c = lex_peek(lexer);
			int needs_next = (c == '<' || c == '>' || (extglob && c > 0 && strchr("?*+@!", c)));
			int next = 0;
			int error = 0;

			if (needs_next) next = lex_peek_at(lexer, 1);

			// Un salto de línea dentro de comillas o de una construcción se guarda tal cual en el historial
			int opens = (c == '\'' || c == '"' || c == '$' || c == '`' || next == '(');
			if (opens) lexer->nesting++;

			if (subscript && c == LEX_END)	error = lex_set_error(lexer, "unexpected EOF while looking for matching `]'", subscript_line);
			else if (c == '[' && (subscript || subscript_opens(lexer))) {
				if (!subscript++) {
					subscript_line = lexer->line;
					lexer->nesting++;
				}
				word_add_char(&word, QUOTE_NONE, lex_advance(lexer));
			}
			else if (subscript && c == ']') {
				if (!--subscript) lexer->nesting--;
				word_add_char(&word, QUOTE_NONE, lex_advance(lexer));
			}
			else if (subscript && lex_is_metachar(c))	word_add_char(&word, QUOTE_NONE, lex_advance(lexer));
			else if (c == '<' && next == '(')	error = scan_construct(lexer, &word, 2, PART_PROCESS_IN, QUOTE_NONE, parse_substitution);
			else if (c == '>' && next == '(')	error = scan_construct(lexer, &word, 2, PART_PROCESS_OUT, QUOTE_NONE, parse_substitution);
			else if (regex && c == '|')		word_add_char(&word, QUOTE_NONE, lex_advance(lexer));
			else if (regex && c == '(')		error = scan_regex_group(lexer, &word);
			else if (c == '(' && !elements && array_allowed(lexer)) {
				word.flags |= TOKEN_FLAG_ARRAY;
				error = scan_array(lexer, &elements);
			}
			else if (lex_is_metachar(c))	break;
			else if (c == '\\') {
				lex_advance(lexer);
				if (lex_peek_raw(lexer) == LEX_END) {
					word_add_char(&word, QUOTE_NONE, '\\');
				} else {
					word.flags |= TOKEN_FLAG_QUOTED;
					word_add_char(&word, QUOTE_SINGLE, lex_advance(lexer));
				}
			}
			else if (c == '\'')				error = scan_single(lexer, &word);
			else if (c == '"')				error = scan_double(lexer, &word);
			else if (c == '$')				error = scan_dollar(lexer, &word, QUOTE_NONE);
			else if (c == '`')				error = scan_backtick(lexer, &word, QUOTE_NONE);
			else if (extglob && next == '(' && strchr("?*+@!", c))	error = scan_extglob(lexer, &word);
			else							word_add_char(&word, QUOTE_NONE, lex_advance(lexer));

			if (opens) lexer->nesting--;
			if (error) {
				if (subscript) lexer->nesting--;
				builder_free(&word);
				token_free_list(elements);
				return (NULL);
			}
		}

		word_flush(&word);
		if (!word.head && word.has_empty) word_add_part(&word, PART_LITERAL, word.empty_quote, &word.pending);
		text_free(&word.pending);

		t_token *token = token_new(lexer, TOKEN_WORD, line);
		token->parts = word.head;
		token->flags = word.flags;
		token->elements = elements;
		return (token);
	}

#pragma endregion

#pragma region "Segments"

	#pragma region "Escape"

		// La barra invertida en cada contexto. En una palabra escapa cualquier carácter; dentro de
		// comillas dobles solo $, `, " y la propia barra, y en un heredoc ni siquiera "
		static void segment_escape(t_lexer *lexer, t_word_builder *word, t_segment_mode mode, t_quote base) {
			lex_advance(lexer);
			int next = lex_peek_raw(lexer);

			if (next == LEX_END) {
				word_add_char(word, base, '\\');
				return;
			}
			int escapes = (mode == SEGMENT_WORD || mode == SEGMENT_MESSAGE || next == '$' || next == '`' || next == '\\' || (next == '"' && (mode == SEGMENT_DOUBLE || mode == SEGMENT_BRACE || mode == SEGMENT_ARITH)));
			if (!escapes) {
				word_add_char(word, base, '\\');
				return;
			}
			word->flags |= TOKEN_FLAG_QUOTED;
			word_add_char(word, QUOTE_SINGLE, lex_advance(lexer));
		}

	#pragma endregion

	#pragma region "Extquote"

		// $'...' y $"..." en la palabra de ${x:-palabra} entre comillas dobles. Con extquote,
		// como fuera de comillas: $'...' es ANSI-C, y en $"..." sobra el $, porque aquí las
		// comillas dobles ya no hacen nada. Sin extquote, como bash: $'...' es texto, y en
		// $"..." se pierde la comilla y el $ se junta con lo que sigue ($"x" es $x)
		static int segment_dollar_quote(t_lexer *lexer, t_word_builder *word) {
			int next = lex_peek_at(lexer, 1);

			if (shell.options.extquote) {
				if (next == '\'') return (scan_ansi(lexer, word));
				return (scan_translation(lexer, 1));
			}
			if (next == '\'') {
				word_add_char(word, QUOTE_DOUBLE, lex_take(lexer));
				return (0);
			}
			lex_take(lexer);
			lex_take(lexer);
			lex_push_text(lexer, "$");
			return (0);
		}

		// Si el $ que va a leerse empieza un $'...' o un $"..." que no se lee como en una palabra:
		// en las comillas dobles de ${x:-palabra} (según extquote) y en la aritmética (se quita el $),
		// salvo dentro de otras comillas dobles anidadas, y en el mensaje de ${x:?palabra} sin
		// extquote, donde el $ es texto y la comilla se lee como siempre
		static int dollar_quote_special(t_lexer *lexer, t_segment_mode mode, int nested_double) {
			int next = lex_peek_at(lexer, 1);

			if (next != '\'' && next != '"') return (0);
			if (mode == SEGMENT_BRACE || mode == SEGMENT_ARITH) return (!nested_double);
			return (mode == SEGMENT_MESSAGE && !shell.options.extquote);
		}

	#pragma endregion

	#pragma region "Arithmetic Subscript"

		// En la aritmética, el índice de nombre[...] no se expande aquí: lo expande el evaluador,
		// una sola vez, como bash ($(( a[$k] )) con k='x]' encuentra la clave x]). Se copia tal
		// cual hasta el ] que lo cierra, sin contar los que van entre comillas o escapados
		static void segment_raw_subscript(t_lexer *lexer, t_word_builder *word, t_quote base) {
			int depth = 0;
			int quote = 0;

			while (lex_peek_raw(lexer) != LEX_END) {
				int c = lex_advance(lexer);
				word_add_char(word, base, c);
				if (c == '\\' && lex_peek_raw(lexer) != LEX_END)	word_add_char(word, base, lex_advance(lexer));
				else if (quote && c == quote)						quote = 0;
				else if (quote)										;
				else if (c == '\'' || c == '"')					quote = c;
				else if (c == '[')									depth++;
				else if (c == ']' && --depth == 0)					return;
			}
		}

	#pragma endregion

	#pragma region "Segments"

		// Trocea un texto en segmentos como lo haría el lexer dentro de una palabra, pero sin que
		// los blancos ni los operadores la terminen. Es el texto de ${x:-palabra}, de los patrones
		// de ${x#patrón} y de los heredocs, que se analizan al expandirlos. Con error a 1 si el
		// texto no se puede analizar, como una comilla sin cerrar
		t_part *lex_segments(const char *text, size_t len, t_segment_mode mode, int *error) {
			t_parser		parser;
			t_word_builder	word = {0};
			t_quote			base = QUOTE_NONE;

			int				nested_double = 0;
			int				as_word = (mode == SEGMENT_WORD || mode == SEGMENT_MESSAGE);

			if (!as_word) base = QUOTE_DOUBLE;
			*error = 0;

			// Con un parser, para que $(case x in x) ...) se lea entero, como en la palabra original
			parser_init(&parser, strndup(text, len), NULL, NULL, SOURCE_EVAL, NULL);
			t_lexer *lexer = &parser.lexer;
			// Lo leído se guarda, para que lex_unread pueda devolverlo cuando $(( resulta ser
			// $( ( y no aritmética, como en el heredoc de $((echo a) )
			lexer->recording = 1;

			int failed = 0;
			int in_name = 0;
			while (!failed) {
				int c = lex_peek(lexer);
				int was_name = in_name;

				if (c == LEX_END) break;
				in_name = 0;
				if (c == '[' && mode == SEGMENT_ARITH && was_name)	segment_raw_subscript(lexer, &word, base);
				else if (c == '\\')								segment_escape(lexer, &word, mode, base);
				else if (c == '\'' && as_word)					failed = scan_single(lexer, &word);
				else if (c == '"' && as_word)					failed = scan_double(lexer, &word);
				else if (c == '"' && !as_word && mode != SEGMENT_HEREDOC) {
					lex_advance(lexer);
					word_add_empty(&word, QUOTE_DOUBLE);
					nested_double = !nested_double;
				}
				else if (c == '$' && dollar_quote_special(lexer, mode, nested_double)) {
					if (mode == SEGMENT_MESSAGE)	word_add_char(&word, QUOTE_SINGLE, lex_take(lexer));
					else if (mode == SEGMENT_ARITH)	lex_take(lexer);
					else							failed = segment_dollar_quote(lexer, &word);
				}
				else if (c == '$')								failed = scan_dollar(lexer, &word, base);
				else if (c == '`')								failed = scan_backtick(lexer, &word, base);
				else {
					in_name = (isalpha(c) || c == '_' || (was_name && isdigit(c)));
					word_add_char(&word, base, lex_advance(lexer));
				}
			}

			if (failed || lexer->error) {
				builder_free(&word);
				parser_free(&parser);
				*error = 1;
				return (NULL);
			}

			word_flush(&word);
			if (!word.head && word.has_empty) word_add_part(&word, PART_LITERAL, word.empty_quote, &word.pending);
			text_free(&word.pending);
			parser_free(&parser);
			return (word.head);
		}

	#pragma endregion

#pragma endregion
