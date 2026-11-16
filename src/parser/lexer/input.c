#pragma region "Includes"

	#include "parser/lexer.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <stdlib.h>
	#include <string.h>
	#include <unistd.h>

#pragma endregion

#pragma region "Echo"

	// set -v: como bash, cada línea según se lee, tal cual, por la salida de errores
	void lex_echo_line(const t_lexer *lexer, const char *line) {
		if (!lexer->echo_input || !shell.options.verbose || !line) return;

		size_t len = strlen(line);
		write_all(STDERR_FILENO, line, len);
		if (!len || line[len - 1] != '\n') write_all(STDERR_FILENO, "\n", 1);
	}

#pragma endregion

#pragma region "Buffers"

	#pragma region "New"

		static t_input *input_new(char *value, size_t len, char *alias) {
			t_input *input = lex_alloc(sizeof(t_input));
			input->value = value;
			input->len = len;
			input->position = 0;
			input->alias = alias;
			input->alias_blank = 0;
			input->replay = 0;
			input->next = NULL;

			return (input);
		}

	#pragma endregion

	#pragma region "Pop"

		// Al terminar el texto de un alias acabado en blanco, la siguiente palabra también puede ser alias
		static void input_pop(t_lexer *lexer) {
			t_input *old = lexer->input;
			lexer->input = old->next;

			if (old->alias && old->alias_blank) lexer->alias_next = 1;

			free(old->value);
			free(old->alias);
			free(old);
		}

	#pragma endregion

	#pragma region "Append Line"

		// Añade una línea al final de la entrada, como si la diera read_line. La línea pasa a ser
		// del lexer. Sirve para las líneas siguientes de un pegado, que se dan de una en una
		void lex_append_line(t_lexer *lexer, char *line) {
			size_t len = strlen(line);
			if (!len) {
				free(line);
				return;
			}
			lex_echo_line(lexer, line);

			t_input *input = input_new(line, len, NULL);
			if (!lexer->input) {
				lexer->input = input;
				return;
			}

			t_input *last = lexer->input;
			while (last->next) last = last->next;
			last->next = input;
		}

	#pragma endregion

	#pragma region "Read More"

		// Añade al final la siguiente línea de la entrada. Devuelve 0 si no hay más
		static int input_read_more(t_lexer *lexer) {
			while (!lexer->source_end) {
				char *line = NULL;
				if (lexer->read_line) line = lexer->read_line(lexer->context);
				if (!line) {
					lexer->source_end = 1;
					break;
				}
				if (!*line) {
					free(line);
					continue;
				}

				lex_append_line(lexer, line);
				return (1);
			}

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Peek"

	#pragma region "Raw At"

		// Carácter en la posición offset a partir del cursor, sin tratar las continuaciones.
		// Lee más líneas de la entrada si hace falta
		static int raw_at(t_lexer *lexer, size_t offset) {
			t_input	*input = lexer->input;
			t_input	*last = NULL;

			while (1) {
				while (input) {
					size_t available = input->len - input->position;
					if (offset < available) return ((unsigned char)input->value[input->position + offset]);

					offset -= available;
					last = input;
					input = input->next;
				}

				if (!input_read_more(lexer)) return (LEX_END);
				if (last)	input = last->next;
				else		input = lexer->input;
			}
		}

	#pragma endregion

	#pragma region "Peek Raw"

		// Carácter actual sin quitar las continuaciones: comillas simples, comentarios y escapes
		int lex_peek_raw(t_lexer *lexer) {
			return (raw_at(lexer, 0));
		}

	#pragma endregion

	#pragma region "Peek"

		// Carácter actual. Una barra invertida seguida de salto de línea es una continuación
		// y se descarta aquí, en un único sitio
		int lex_peek(t_lexer *lexer) {
			while (raw_at(lexer, 0) == '\\' && raw_at(lexer, 1) == '\n') {
				int		recording = lexer->recording;
				t_text	*capture = lexer->capture;

				lexer->recording = 0;
				lexer->capture = NULL;
				lexer->continuation = 1;
				lex_advance(lexer);
				lex_advance(lexer);
				lexer->continuation = 0;
				lexer->recording = recording;
				lexer->capture = capture;
			}

			return (raw_at(lexer, 0));
		}

	#pragma endregion

	#pragma region "Peek At"

		// Carácter en la posición offset, saltando las continuaciones sin consumirlas
		int lex_peek_at(t_lexer *lexer, size_t offset) {
			size_t raw = 0;
			size_t logical = 0;

			while (1) {
				int c = raw_at(lexer, raw);
				if (c == '\\' && raw_at(lexer, raw + 1) == '\n') {
					raw += 2;
					continue;
				}
				if (logical == offset || c == LEX_END) return (c);

				raw++;
				logical++;
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "History"

	// Cómo se une al historial la línea siguiente, según cómo terminó la anterior
	enum e_history_newline {
		HISTORY_NONE,				// no se está al principio de una línea
		HISTORY_TOKEN,				// salto de línea que cierra un token: "; " o " " según el token anterior
		HISTORY_KEEP,				// dentro de comillas, tras un comentario o con lithist: salto de línea
		HISTORY_JOIN,				// continuación con \: sin separador
		HISTORY_SPACE,				// entre los elementos de un array: un espacio
		HISTORY_APPENDED			// cuerpo de heredoc: el salto de línea ya está en el texto
	};

	#pragma region "No Semicolon"

		// Tokens detrás de los que bash no pone ';' al unir las líneas. Se añaden elif y |&,
		// que bash olvida y con los que la orden del historial daría un error de sintaxis
		static int no_semicolon_after(t_token_type type) {
			switch (type) {
				case TOKEN_NEWLINE: case TOKEN_LBRACE: case TOKEN_LPAREN: case TOKEN_RPAREN:
				case TOKEN_SEMI: case TOKEN_AMP: case TOKEN_PIPE: case TOKEN_PIPE_AMP:
				case TOKEN_AND_IF: case TOKEN_OR_IF: case TOKEN_DSEMI: case TOKEN_SEMI_AMP: case TOKEN_DSEMI_AMP:
				case TOKEN_CASE: case TOKEN_DO: case TOKEN_ELSE: case TOKEN_ELIF: case TOKEN_IF: case TOKEN_THEN:
				case TOKEN_UNTIL: case TOKEN_WHILE: case TOKEN_IN:
					return (1);
				default:
					return (0);
			}
		}

	#pragma endregion

	#pragma region "Starts With In"

		// La línea que empieza en start empieza por la palabra in, como en for i + in 1 2
		static int starts_with_in(const t_input *input, size_t start) {
			size_t i = start;

			while (i < input->len && (input->value[i] == ' ' || input->value[i] == '\t')) i++;
			if (i + 2 > input->len || strncmp(input->value + i, "in", 2)) return (0);
			if (i + 2 == input->len) return (1);
			return (strchr(" \t\n;", input->value[i + 2]) != NULL);
		}

	#pragma endregion

	#pragma region "Delimiter"

		// Separador entre dos líneas de una orden, como bash con cmdhist: if true; then echo a; fi
		static const char *history_delimiter(const t_lexer *lexer, const t_input *input, size_t start) {
			t_token_type before = lexer->before_last_type;
			t_token_type third = lexer->third_last_type;

			if (before == TOKEN_WORD && (third == TOKEN_FUNCTION || third == TOKEN_CASE)) return (" ");
			if (before == TOKEN_WORD && (third == TOKEN_FOR || third == TOKEN_SELECT) && starts_with_in(input, start)) return (" ");
			if (no_semicolon_after(before)) return (" ");
			return ("; ");
		}

	#pragma endregion

	#pragma region "Line Start"

		// Primer carácter de una línea: se une a la anterior según cómo terminó
		static void history_line_start(t_lexer *lexer, const t_input *input, size_t start) {
			int		kind = lexer->history_newline;
			t_text	*text = lexer->history;

			lexer->history_newline = HISTORY_NONE;
			lexer->history_line_quoted = (lexer->nesting || lexer->reading_heredoc);
			if (kind == HISTORY_KEEP) text_append_char(text, '\n');
			if (kind == HISTORY_SPACE) text_append_char(text, ' ');
			if (kind != HISTORY_TOKEN && kind != HISTORY_APPENDED) return;

			// Los cuerpos de los heredocs van con sus saltos de línea
			if (lexer->reading_heredoc) {
				if (kind == HISTORY_TOKEN) text_append_char(text, '\n');
				return;
			}
			if (kind == HISTORY_APPENDED && shell.options.lithist) return;

			// Detrás de un salto de línea, como el final de un heredoc, sobra el ';'
			const char *delimiter = history_delimiter(lexer, input, start);
			if (text->len && text->value[text->len - 1] == '\n' && *delimiter == ';') delimiter++;
			text_append(text, delimiter, strlen(delimiter));
		}

	#pragma endregion

	#pragma region "Char"

		// Sin cmdhist, como bash: cada línea va tal como se escribió (con la \ de una continuación)
		// y en su propia entrada, separadas aquí por saltos de línea. Una línea que no es la
		// primera y solo tiene un comentario no entra, salvo dentro de comillas o de un heredoc, o
		// con lithist
		static void history_line_end(t_lexer *lexer) {
			t_text	*text = lexer->history;
			char	*newline = NULL;
			for (size_t i = text->len; i > 0 && !newline; --i)
				if (text->value[i - 1] == '\n') newline = text->value + i - 1;

			lexer->history_newline = HISTORY_KEEP;
			lexer->comment_seen = 0;
			if (!newline || lexer->history_line_quoted || shell.options.lithist) return;

			const char *line = newline + 1;
			while (*line == ' ' || *line == '\t') line++;
			if (*line != '#') return;
			text->len = (size_t)(newline - text->value);
			text->value[text->len] = '\0';
		}

		// Apunta en el historial un carácter leído de la entrada. El texto de los alias no
		// cuenta, y lo devuelto por lex_unread ya se apuntó al leerlo la primera vez
		static void history_char(t_lexer *lexer, const t_input *input, char c) {
			if (!lexer->history || input->alias || input->replay) return;
			if (lexer->history_newline) history_line_start(lexer, input, input->position - 1);

			if (!shell.options.cmdhist) {
				if (c != '\n')	text_append_char(lexer->history, c);
				else			history_line_end(lexer);
				return;
			}

			// Como en bash, una continuación con \ fuera de comillas desaparece
			int removed = (lexer->continuation && !lexer->nesting && !lexer->reading_heredoc);
			if (c != '\n') {
				if (!removed) text_append_char(lexer->history, c);
				return;
			}

			if (lexer->reading_heredoc) {
				text_append_char(lexer->history, '\n');
				lexer->history_newline = HISTORY_APPENDED;
			}
			else if (removed)																lexer->history_newline = HISTORY_JOIN;
			else if (lexer->nesting || lexer->comment_seen || shell.options.lithist)		lexer->history_newline = HISTORY_KEEP;
			else if (lexer->in_array)														lexer->history_newline = HISTORY_SPACE;
			else																			lexer->history_newline = HISTORY_TOKEN;
			lexer->comment_seen = 0;
		}

	#pragma endregion

	#pragma region "Finish Line"

		// Tras un error, la entrada del historial lleva la línea entera aunque no se haya leído
		void lex_history_finish_line(t_lexer *lexer) {
			if (!lexer->history || lexer->history_newline) return;

			for (const t_input *input = lexer->input; input; input = input->next) {
				if (input->alias || input->replay) continue;
				for (size_t i = input->position; i < input->len; ++i) {
					if (input->value[i] == '\n') return;
					text_append_char(lexer->history, input->value[i]);
				}
			}
		}

	#pragma endregion

	#pragma region "Reset"

		// Empieza la entrada de la orden siguiente
		void lex_history_reset(t_lexer *lexer) {
			lexer->history_newline = HISTORY_NONE;
			lexer->comment_seen = 0;
			lexer->history_line_quoted = 0;
		}

	#pragma endregion

#pragma endregion

#pragma region "Advance"

	// Consume el carácter actual. Solo cuenta líneas el texto de la entrada, no el de los alias
	int lex_advance(t_lexer *lexer) {
		while (lexer->input && lexer->input->position >= lexer->input->len)
			input_pop(lexer);

		if (!lexer->input && !input_read_more(lexer)) return (LEX_END);

		t_input	*input = lexer->input;

		// Al empezar una línea de la entrada se guarda entera, sin el '\n', para los mensajes de error
		if (!input->alias && !input->replay && input->position == 0) {
			size_t len = input->len;
			if (len && input->value[len - 1] == '\n') len--;
			lexer->line_text.len = 0;
			text_append(&lexer->line_text, input->value, len);
		}

		char c = input->value[input->position++];
		history_char(lexer, input, c);
		if (!input->alias) {
			lexer->input_read = 1;
			lexer->ends_in_newline = (c == '\n');
			if (c == '\n') lexer->line++;
			if (lexer->capture) text_append_char(lexer->capture, c);
		}
		if (lexer->recording) text_append_char(&lexer->record, c);

		return ((unsigned char)c);
	}

#pragma endregion

#pragma region "Take"

	// Consume el carácter actual quitando antes las continuaciones. Es la forma normal de avanzar;
	// lex_advance a secas solo se usa justo después de lex_peek_raw, en contextos sin continuaciones
	int lex_take(t_lexer *lexer) {
		lex_peek(lexer);
		return (lex_advance(lexer));
	}

#pragma endregion

#pragma region "Unread"

	t_lex_mark lex_mark(t_lexer *lexer) {
		t_lex_mark mark = { lexer->record.len, 0, lexer->line };

		if (lexer->capture) mark.capture_len = lexer->capture->len;
		return (mark);
	}

	// Devuelve a la entrada todo lo leído desde la marca. Sirve para volver atrás
	// cuando $(( o (( resultan no ser aritmética. La captura de la sustitución en curso
	// también vuelve atrás, porque el texto se va a leer otra vez
	void lex_unread(t_lexer *lexer, t_lex_mark mark) {
		size_t	len = lexer->record.len - mark.record_len;
		char	*value = lex_alloc(len + 1);

		memcpy(value, lexer->record.value + mark.record_len, len);
		value[len] = '\0';

		lexer->record.len = mark.record_len;
		lexer->record.value[mark.record_len] = '\0';
		lexer->line = mark.line;
		if (lexer->capture && lexer->capture->len > mark.capture_len) {
			lexer->capture->len = mark.capture_len;
			lexer->capture->value[mark.capture_len] = '\0';
		}

		while (lexer->input && lexer->input->position >= lexer->input->len)
			input_pop(lexer);

		t_input *input = input_new(value, len, NULL);
		input->replay = 1;
		input->next = lexer->input;
		lexer->input = input;
	}

	// Cambia lo leído desde la marca por text en el texto original del token y en la captura de
	// la sustitución en curso, sin volver a leerlo
	void lex_rewrite(t_lexer *lexer, t_lex_mark mark, const char *text) {
		size_t len = strlen(text);

		if (lexer->record.len >= mark.record_len) {
			lexer->record.len = mark.record_len;
			if (lexer->record.value) lexer->record.value[mark.record_len] = '\0';
			if (lexer->recording) text_append(&lexer->record, text, len);
		}
		if (lexer->capture && lexer->capture->len > mark.capture_len) {
			lexer->capture->len = mark.capture_len;
			lexer->capture->value[mark.capture_len] = '\0';
			text_append(lexer->capture, text, len);
		}
	}

	// Cambia lo leído desde la marca por text, que se lee a continuación como si estuviera en la
	// entrada: el texto original del token y la captura de la sustitución en curso llevan text.
	// Las líneas leídas siguen contadas, aunque text tenga otras
	void lex_replace(t_lexer *lexer, t_lex_mark mark, const char *text) {
		int lines = lexer->line;

		lexer->record.len = mark.record_len;
		if (lexer->record.value) lexer->record.value[mark.record_len] = '\0';
		if (lexer->capture && lexer->capture->len > mark.capture_len) {
			lexer->capture->len = mark.capture_len;
			lexer->capture->value[mark.capture_len] = '\0';
		}
		for (const char *c = text; *c; ++c)
			if (*c == '\n') lines--;
		lexer->line = lines;
		lex_push_text(lexer, text);
	}

	// Pone un texto delante de lo que queda por leer, como si estuviera en la entrada
	void lex_push_text(t_lexer *lexer, const char *text) {
		size_t	len = strlen(text);
		char	*value = lex_alloc(len + 1);

		memcpy(value, text, len + 1);
		while (lexer->input && lexer->input->position >= lexer->input->len)
			input_pop(lexer);

		t_input *input = input_new(value, len, NULL);
		input->replay = 1;
		input->next = lexer->input;
		lexer->input = input;
	}

#pragma endregion

#pragma region "Line Column"

	// Posición de lectura dentro de la línea actual, para señalar el texto de un error. El '\n'
	// que se acaba de leer aún es de la línea actual, que es la que guarda line_text
	size_t lex_line_column(const t_lexer *lexer) {
		for (const t_input *input = lexer->input; input; input = input->next) {
			if (input->alias || input->replay) continue;
			if (!input->position) break;

			size_t start = input->position;
			if (input->value[start - 1] == '\n') start--;
			while (start && input->value[start - 1] != '\n') start--;
			return (input->position - start);
		}

		return (lexer->line_text.len);
	}

#pragma endregion

#pragma region "Alias"

	#pragma region "Push"

		// El valor se lee como si estuviera en la entrada. El espacio final cierra la última
		// palabra dentro del propio alias, que así no se vuelve a expandir al leerla
		void lex_push_alias(t_lexer *lexer, const char *name, const char *value) {
			size_t	len = strlen(value);
			char	*copy = lex_alloc(len + 2);

			memcpy(copy, value, len);
			copy[len] = ' ';
			copy[len + 1] = '\0';

			t_input *input = input_new(copy, len + 1, lex_strdup(name));
			input->alias_blank = (len && (value[len - 1] == ' ' || value[len - 1] == '\t' || value[len - 1] == '\n'));
			input->next = lexer->input;
			lexer->input = input;
		}

	#pragma endregion

	#pragma region "Active"

		// Un alias no se expande mientras se está leyendo su propio texto
		int lex_alias_active(t_lexer *lexer, const char *name) {
			for (t_input *input = lexer->input; input; input = input->next) {
				if (input->alias && input->position < input->len && !strcmp(input->alias, name)) return (1);
			}

			return (0);
		}

	#pragma endregion

#pragma endregion
