#pragma region "Includes"

	#include "parser/lexer.h"

	#include <stdlib.h>
	#include <string.h>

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

				size_t len = strlen(line);
				if (!len) {
					free(line);
					continue;
				}

				t_input *input = input_new(line, len, NULL);
				if (!lexer->input) {
					lexer->input = input;
					return (1);
				}

				t_input *last = lexer->input;
				while (last->next) last = last->next;
				last->next = input;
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
				lex_advance(lexer);
				lex_advance(lexer);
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
