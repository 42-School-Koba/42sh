#pragma region "Includes"

	#include "parser/lexer.h"

	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Delimiter"

	#pragma region "Double Quotes"

		// Contenido de "..." a partir de la comilla de apertura. Devuelve la posición tras el cierre
		static size_t remove_double(const char *text, size_t i, t_text *out) {
			i++;
			while (text[i] && text[i] != '"') {
				if (text[i] == '\\' && text[i + 1] && strchr("$`\"\\\n", text[i + 1])) i++;
				text_append_char(out, text[i++]);
			}
			if (text[i]) i++;

			return (i);
		}

	#pragma endregion

	#pragma region "Single Quotes"

		// Contenido de '...' o de $'...' a partir de la comilla de apertura, sin traducir los escapes
		static size_t remove_single(const char *text, size_t i, t_text *out, int ansi) {
			i++;
			while (text[i] && text[i] != '\'') {
				if (ansi && text[i] == '\\' && text[i + 1]) text_append_char(out, text[i++]);
				text_append_char(out, text[i++]);
			}
			if (text[i]) i++;

			return (i);
		}

	#pragma endregion

	#pragma region "Delimiter"

		// Delimitador de un heredoc: la palabra original sin comillas y sin expandir nada.
		// << "$x" espera la línea $x
		char *heredoc_delimiter(const char *text) {
			t_text	out = {0};
			size_t	i = 0;

			while (text[i]) {
				int ansi = (text[i] == '$' && (text[i + 1] == '\'' || text[i + 1] == '"'));
				if (ansi) i++;

				if (text[i] == '\'')					i = remove_single(text, i, &out, ansi);
				else if (text[i] == '"')				i = remove_double(text, i, &out);
				else if (text[i] == '\\' && text[i + 1])	{ text_append_char(&out, text[i + 1]); i += 2; }
				else									text_append_char(&out, text[i++]);
			}

			return (text_take(&out));
		}

	#pragma endregion

#pragma endregion

#pragma region "Pending"

	#pragma region "Free"

		void heredoc_free(t_heredoc *heredoc) {
			if (!heredoc) return;

			free(heredoc->delimiter);
			free(heredoc->body);
			free(heredoc);
		}

	#pragma endregion

	#pragma region "Add"

		// El cuerpo se lee al llegar al siguiente salto de línea, en el orden de los <<. La entrada
		// lleva su propia copia del delimitador para poder leer el cuerpo aunque el nodo ya no exista.
		// Sin heredoc, el cuerpo se lee y se descarta, como en el volcado de tokens
		void lex_expect_heredoc(t_lexer *lexer, t_heredoc *heredoc, const char *word, int strip_tabs, int expand) {
			t_pending_heredoc *pending = lex_alloc(sizeof(t_pending_heredoc));
			pending->heredoc = heredoc;
			pending->delimiter = heredoc_delimiter(word);
			pending->strip_tabs = strip_tabs;
			pending->expand = expand;
			pending->bodies = NULL;
			pending->next = NULL;

			t_pending_heredoc **tail = &lexer->heredocs;
			while (*tail) tail = &(*tail)->next;
			*tail = pending;
		}

		void lex_add_heredoc(t_lexer *lexer, t_heredoc *heredoc, const char *word) {
			lex_expect_heredoc(lexer, heredoc, word, heredoc->strip_tabs, heredoc->expand);
		}

	#pragma endregion

	#pragma region "Detach"

		// Los cuerpos se seguirán leyendo, pero ya no se guardan en ningún nodo
		void lex_detach_heredocs(t_pending_heredoc *list) {
			for (; list; list = list->next) list->heredoc = NULL;
		}

	#pragma endregion

	#pragma region "Tail"

		// Suelta una referencia, y la que esa tenía de la sustitución de fuera
		void heredoc_tail_release(t_heredoc_tail *tail) {
			while (tail && --tail->refs == 0) {
				t_heredoc_tail *outer = tail->outer;
				text_free(&tail->text);
				free(tail);
				tail = outer;
			}
		}

		// El cuerpo leído, con su delimitador si apareció, va al texto de cada sustitución que lo
		// contiene, para que al ejecutarla tenga su heredoc completo
		static void tail_append(const t_pending_heredoc *pending, const t_text *body, int closed) {
			for (t_heredoc_tail *tail = pending->bodies; tail; tail = tail->outer) {
				text_append(&tail->text, body->value, body->len);
				if (!closed) continue;
				text_append(&tail->text, pending->delimiter, strlen(pending->delimiter));
				text_append_char(&tail->text, '\n');
			}
		}

	#pragma endregion

	#pragma region "Drop"

		// Descarta los heredocs pendientes sin leer sus cuerpos
		void lex_drop_heredocs(t_pending_heredoc **list) {
			while (*list) {
				t_pending_heredoc *next = (*list)->next;
				heredoc_tail_release((*list)->bodies);
				free((*list)->delimiter);
				free(*list);
				*list = next;
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "Body"

	#pragma region "Read Line"

		// Lee una línea del cuerpo sin su '\n'. Si el delimitador no lleva comillas, \ y salto
		// de línea unen dos líneas, como en bash. Devuelve 0 si la entrada ya ha terminado
		static int read_body_line(t_lexer *lexer, const t_pending_heredoc *pending, t_text *line, int *newline) {
			int read_any = 0;

			line->len = 0;
			*newline = 0;
			while (1) {
				int c;
				if (pending->expand)	c = lex_peek(lexer);
				else					c = lex_peek_raw(lexer);
				if (c == LEX_END) return (read_any);

				lex_advance(lexer);
				read_any = 1;
				if (c == '\n') {
					*newline = 1;
					return (1);
				}
				if (pending->strip_tabs && c == '\t' && !line->len) continue;
				text_append_char(line, c);
			}
		}

	#pragma endregion

	#pragma region "Is Delimiter"

		static int is_delimiter(const t_text *line, const char *delimiter) {
			size_t len = strlen(delimiter);

			if (line->len != len) return (0);
			return (!len || !memcmp(line->value, delimiter, len));
		}

	#pragma endregion

	#pragma region "Last Line"

		// Línea del último carácter leído de la entrada
		int lex_last_line(const t_lexer *lexer) {
			if (lexer->ends_in_newline && lexer->line > 1) return (lexer->line - 1);
			return (lexer->line);
		}

	#pragma endregion

	#pragma region "EOF Warning"

		// El aviso lleva la línea en la que empezó el cuerpo y la última que se ha leído
		static void eof_warning(t_lexer *lexer, const t_pending_heredoc *pending, int start_line) {
			char *message = lex_alloc(strlen(pending->delimiter) + 128);

			sprintf(message, "here-document at line %d delimited by end-of-file (wanted `%s')", start_line, pending->delimiter);
			parser_warning(lexer, message, lex_last_line(lexer));
			free(message);
		}

	#pragma endregion

	#pragma region "Read"

		// Lee el cuerpo hasta la línea que coincide con el delimitador o hasta el final de la entrada.
		// Como bash, la línea del heredoc es la del salto de línea tras el que empieza el cuerpo
		static void read_heredoc(t_lexer *lexer, const t_pending_heredoc *pending) {
			t_text	body = {0};
			t_text	line = {0};
			int		newline;
			int		start_line = lex_last_line(lexer);
			int		closed = 0;

			while (1) {
				int read_any = read_body_line(lexer, pending, &line, &newline);
				if (read_any && is_delimiter(&line, pending->delimiter)) {
					closed = 1;
					break;
				}
				if (!read_any) {
					eof_warning(lexer, pending, start_line);
					break;
				}

				text_append(&body, line.value, line.len);
				text_append_char(&body, '\n');
				if (!newline) {
					eof_warning(lexer, pending, start_line);
					break;
				}
			}
			text_free(&line);
			tail_append(pending, &body, closed);

			t_heredoc *heredoc = pending->heredoc;
			if (!heredoc) {
				text_free(&body);
				return;
			}

			free(heredoc->body);
			heredoc->body = text_take(&body);
			heredoc->line = start_line;
		}

	#pragma endregion

	#pragma region "Read All"

		// Lee los cuerpos de todos los heredocs pendientes, justo después de un salto de línea.
		// Su texto no forma parte de ningún token. Para los errores, la línea que se muestra sigue
		// siendo la del salto de línea, pero el número pasa a ser el de la última línea leída
		void lex_read_heredocs(t_lexer *lexer) {
			int		recording = lexer->recording;
			t_text	shown_line = lexer->line_text;

			lexer->recording = 0;
			lexer->reading_heredoc = 1;
			memset(&lexer->line_text, 0, sizeof(t_text));
			while (lexer->heredocs) {
				t_pending_heredoc *pending = lexer->heredocs;
				lexer->heredocs = pending->next;

				read_heredoc(lexer, pending);
				heredoc_tail_release(pending->bodies);
				free(pending->delimiter);
				free(pending);
			}

			text_free(&lexer->line_text);
			lexer->line_text = shown_line;
			lexer->recording = recording;
			lexer->reading_heredoc = 0;
			lexer->heredoc_end_line = lex_last_line(lexer);
		}

	#pragma endregion

	#pragma region "Read After Line"

		// Tras un error de sintaxis, bash descarta el resto de la línea y lee los cuerpos pendientes
		// antes de informar del error
		void lex_read_heredocs_after_line(t_lexer *lexer) {
			int c;

			if (!lexer->heredocs) return;
			while ((c = lex_peek_raw(lexer)) != '\n' && c != LEX_END) lex_advance(lexer);
			if (c == '\n') lex_advance(lexer);

			lex_read_heredocs(lexer);
		}

	#pragma endregion

#pragma endregion
