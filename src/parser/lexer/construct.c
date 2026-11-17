#pragma region "Includes"

	#include "parser/lexer.h"
	#include "executor/function.h"
	#include "internal/localization.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Error"

	#pragma region "Set Error"

		// Guarda solo el primer error. Devuelve -1 para poder escribir return (lex_set_error(...))
		int lex_set_error(t_lexer *lexer, const char *message, int line) {
			if (!lexer->error) {
				lexer->error = lex_strdup(message);
				lexer->error_line = line;
			}

			return (-1);
		}

	#pragma endregion

	#pragma region "EOF Error"

		static int eof_error(t_lexer *lexer, const char *close, int line) {
			char message[128];

			snprintf(message, sizeof(message), "unexpected EOF while looking for matching `%s'", close);
			return (lex_set_error(lexer, message, line));
		}

	#pragma endregion

	#pragma region "Depth"

		// Pasado el tope de anidamiento, o con la pila de C casi agotada: con una pila pequeña
		// (ulimit -s) los 1000 niveles del tope no caben, y menos con ASan
		int lex_too_deep(const t_lexer *lexer) {
			return (lexer->depth >= LEX_MAX_DEPTH || executor_stack_exhausted());
		}

		// Cada construcción anidada suma un nivel. Pasado el tope, error en vez de desbordar la pila
		int lex_depth_enter(t_lexer *lexer) {
			if (lex_too_deep(lexer)) return (lex_set_error(lexer, "syntax error: nesting too deep", lexer->line));

			lexer->depth++;
			return (0);
		}

		void lex_depth_leave(t_lexer *lexer) {
			lexer->depth--;
		}

	#pragma endregion

	#pragma region "EOF Line"

		// Línea del final de la entrada. Si la última línea no acaba en '\n', bash la cuenta igual
		int lex_eof_line(t_lexer *lexer) {
			if (lexer->input_read && !lexer->ends_in_newline) return (lexer->line + 1);
			return (lexer->line);
		}

	#pragma endregion

#pragma endregion

#pragma region "Copy"

	// Las funciones de copia leen una construcción anidada y la añaden entera, con sus
	// delimitadores, al texto de la construcción que la contiene

	static int copy_dollar(t_lexer *lexer, t_text *out);
	static int copy_command(t_lexer *lexer, t_text *out, int line);
	static int copy_balanced(t_lexer *lexer, t_text *out, char open, char close, int comments, int line);

	#pragma region "Take"

		// take quita antes las continuaciones; take_raw no, para comillas simples y comentarios
		static void take(t_lexer *lexer, t_text *out) {
			text_append_char(out, lex_take(lexer));
		}

		static void take_raw(t_lexer *lexer, t_text *out) {
			text_append_char(out, lex_advance(lexer));
		}

	#pragma endregion

	#pragma region "Escape"

		// Una barra invertida y el carácter que protege, que se lee sin tratar continuaciones
		static void copy_escape(t_lexer *lexer, t_text *out) {
			take(lexer, out);
			if (lex_peek_raw(lexer) != LEX_END) take_raw(lexer, out);
		}

	#pragma endregion

	#pragma region "Single Quotes"

		static int copy_single(t_lexer *lexer, t_text *out) {
			int line = lexer->line;
			int saved_quote = lexer->quote;

			take(lexer, out);
			lexer->quote = '\'';
			while (1) {
				int c = lex_peek_raw(lexer);
				if (c == LEX_END) break;

				take_raw(lexer, out);
				if (c == '\'') {
					lexer->quote = saved_quote;
					return (0);
				}
			}
			lexer->quote = saved_quote;
			return (eof_error(lexer, "'", line));
		}

	#pragma endregion

	#pragma region "Backticks"

		static int copy_backtick(t_lexer *lexer, t_text *out) {
			int line = lexer->line;

			take(lexer, out);
			while (1) {
				int c = lex_peek(lexer);
				if (c == LEX_END)	return (eof_error(lexer, "`", line));
				if (c == '\\')		{ copy_escape(lexer, out); continue; }

				take(lexer, out);
				if (c == '`') return (0);
			}
		}

	#pragma endregion

	#pragma region "Double Quotes"

		static int copy_double_content(t_lexer *lexer, t_text *out) {
			int line = lexer->line;

			take(lexer, out);
			while (1) {
				int c = lex_peek(lexer);
				if (c == LEX_END)	return (eof_error(lexer, "\"", line));
				if (c == '\\')		{ copy_escape(lexer, out); continue; }
				if (c == '$')		{ if (copy_dollar(lexer, out)) return (-1); continue; }
				if (c == '`')		{ if (copy_backtick(lexer, out)) return (-1); continue; }

				take(lexer, out);
				if (c == '"') return (0);
			}
		}

	#pragma endregion

	#pragma region "Double Quotes Depth"

		static int copy_double(t_lexer *lexer, t_text *out) {
			if (lex_depth_enter(lexer)) return (-1);

			int saved_quote = lexer->quote;
			lexer->quote = '"';
			int result = copy_double_content(lexer, out);
			lexer->quote = saved_quote;
			lex_depth_leave(lexer);
			return (result);
		}

	#pragma endregion

	#pragma region "ANSI-C"

		static int copy_ansi(t_lexer *lexer, t_text *out) {
			int line = lexer->line;
			int saved_quote = lexer->quote;

			take(lexer, out);
			take(lexer, out);
			lexer->quote = '\'';
			while (1) {
				int c = lex_peek_raw(lexer);
				if (c == LEX_END)	break;
				if (c == '\\')		{ copy_escape(lexer, out); continue; }

				take_raw(lexer, out);
				if (c == '\'') {
					lexer->quote = saved_quote;
					return (0);
				}
			}
			lexer->quote = saved_quote;
			return (eof_error(lexer, "'", line));
		}

	#pragma endregion

	#pragma region "Dollar"

		static int copy_translation(t_lexer *lexer, t_text *out);

		// $(...), ${...}, $[...], $'...' y $"..." dentro de otra construcción
		static int copy_dollar(t_lexer *lexer, t_text *out) {
			int next = lex_peek_at(lexer, 1);
			int line = lexer->line;

			if (next == '\'') return (copy_ansi(lexer, out));
			if (next == '"') return (copy_translation(lexer, out));

			take(lexer, out);
			if (next == '(' && lex_peek_at(lexer, 1) == '(') { take(lexer, out); return (copy_balanced(lexer, out, '(', ')', 0, line)); }
			if (next == '(') { take(lexer, out); return (copy_command(lexer, out, line)); }
			if (next == '{') { take(lexer, out); return (copy_balanced(lexer, out, '{', '}', 0, line)); }
			if (next == '[') { take(lexer, out); return (copy_balanced(lexer, out, '[', ']', 0, line)); }
			if (next == '"') return (copy_double(lexer, out));

			return (0);
		}

		// $"..." dentro de ${...}, $((...)) o $[...], como parse_matched_pair de bash: se cambia por
		// el texto traducido entre comillas, también en el texto original. Dentro de comillas
		// dobles, solo con extquote; sin ella se queda como está
		static int copy_translation(t_lexer *lexer, t_text *out) {
			int in_double = (lexer->quote == '"' || lexer->double_construct);
			if (in_double && !shell.options.extquote) {
				take(lexer, out);
				return (copy_double(lexer, out));
			}

			int			line = lexer->line;
			t_lex_mark	mark = lex_mark(lexer);
			t_text		raw = {0};
			lex_take(lexer);
			if (copy_double(lexer, &raw)) return (text_free(&raw), -1);

			char *message = ft_strndup(raw.value + 1, (raw.len >= 2) ? raw.len - 2 : 0);
			if (shell.startup.dump_strings) locale_dump(message, line);
			char *translated = locale_translate(message);
			char *replacement = locale_quote(translated, in_double);
			text_append(out, replacement, strlen(replacement));
			lex_rewrite(lexer, mark, replacement);
			text_free(&raw);
			free(message);
			free(translated);
			free(replacement);
			return (0);
		}

	#pragma endregion

	#pragma region "Command"

		// $(...) dentro de otra construcción, como ${x:-$(...)}. El contenido lo analiza el parser
		static int copy_command(t_lexer *lexer, t_text *out, int line) {
			t_text	content = {0};
			int		saved_quote = lexer->quote;
			int		saved_double = lexer->double_construct;

			lexer->quote = 0;
			lexer->double_construct = 0;
			int failed = parse_substitution(lexer, &content, line);
			lexer->quote = saved_quote;
			lexer->double_construct = saved_double;
			if (failed) return (text_free(&content), -1);
			text_append(out, content.value, content.len);
			text_append_char(out, ')');
			text_free(&content);
			return (0);
		}

	#pragma endregion

	#pragma region "Comment"

		// Un comentario dentro de $(...) llega hasta el final de la línea, aunque contenga ')'
		static void copy_comment(t_lexer *lexer, t_text *out) {
			while (lex_peek_raw(lexer) != '\n' && lex_peek_raw(lexer) != LEX_END)
				take_raw(lexer, out);
		}

	#pragma endregion

	#pragma region "Balanced"

		// Copia hasta el cierre que equilibra la apertura, que ya se ha leído, y añade también el cierre.
		// Con comments, un # al principio de una palabra empieza un comentario, como dentro de $(...)
		static int copy_balanced_content(t_lexer *lexer, t_text *out, char open, char close, int comments, int line) {
			int depth = 0;
			int word_start = 1;

			while (1) {
				int c = lex_peek(lexer);
				if (c == LEX_END) {
					char close_text[2] = { close, '\0' };
					if (comments) return (eof_error(lexer, close_text, lex_eof_line(lexer)));
					return (eof_error(lexer, close_text, line));
				}

				int error = 0;
				if (c == '\\')							copy_escape(lexer, out);
				else if (c == '\'')						error = copy_single(lexer, out);
				else if (c == '"')						error = copy_double(lexer, out);
				else if (c == '`')						error = copy_backtick(lexer, out);
				else if (c == '$')						error = copy_dollar(lexer, out);
				else if (c == '#' && comments && word_start)	copy_comment(lexer, out);
				else {
					take(lexer, out);
					if (c == open) depth++;
					if (c == close && depth-- == 0) return (0);
				}
				if (error) return (-1);

				word_start = (c != '\\' && lex_is_metachar(c));
			}
		}

		static int copy_balanced(t_lexer *lexer, t_text *out, char open, char close, int comments, int line) {
			if (lex_depth_enter(lexer)) return (-1);

			int result = copy_balanced_content(lexer, out, open, close, comments, line);
			lex_depth_leave(lexer);
			return (result);
		}

	#pragma endregion

#pragma endregion

#pragma region "Scan"

	// Las funciones de escaneo leen el contenido de una construcción cuya apertura ya se ha
	// consumido, lo dejan en out sin los delimitadores y consumen el cierre

	#pragma region "Drop Close"

		static int drop_close(t_text *out, int result) {
			if (!result && out->len) out->value[--out->len] = '\0';
			return (result);
		}

	#pragma endregion

	#pragma region "Command"

		// $(...), <(...) y >(...) sin parser: el final se busca contando paréntesis y respetando
		// comillas. Con parser se usa parse_substitution, que resuelve también un case dentro
		int scan_command_body(t_lexer *lexer, t_text *out, int start_line) {
			return (drop_close(out, copy_balanced(lexer, out, '(', ')', 1, start_line)));
		}

		// $(( que no era aritmética: como el parse_matched_pair de bash, solo se cuentan paréntesis
		// y comillas, sin comentarios, y un final de la entrada se da en la línea del $((
		int scan_dparen_command_body(t_lexer *lexer, t_text *out, int start_line) {
			return (drop_close(out, copy_balanced(lexer, out, '(', ')', 0, start_line)));
		}

		// Al expandir ese $(...), bash vuelve a leer su texto como órdenes (xparse_dolparen), y un
		// comentario puede comerse el ) que lo cerraba: $((echo a #); echo b). Devuelve 1 si el texto,
		// leído así, no llega a cerrarse. Sin mostrar nada: los demás errores los da el hijo
		int lex_substitution_unclosed(const char *text) {
			t_lexer	lexer;
			t_text	out = {0};

			lexer_init(&lexer, ft_strjoin(text, ")", J_FREE_NONE), NULL, NULL, 0);
			int result = scan_command_body(&lexer, &out, 1);
			text_free(&out);
			lexer_free(&lexer);
			return (result != 0);
		}

	#pragma endregion

	#pragma region "Brace"

		// ${...}. Las llaves se cuentan: ${x:-{a}} termina en la segunda }
		int scan_brace_body(t_lexer *lexer, t_text *out, int start_line) {
			return (drop_close(out, copy_balanced(lexer, out, '{', '}', 0, start_line)));
		}

	#pragma endregion

	#pragma region "Bracket"

		// $[...], la aritmética antigua
		int scan_bracket_body(t_lexer *lexer, t_text *out, int start_line) {
			return (drop_close(out, copy_balanced(lexer, out, '[', ']', 0, start_line)));
		}

	#pragma endregion

	#pragma region "Extglob"

		// @(...), *(...), +(...), ?(...) y !(...) con extglob. El texto se queda con sus delimitadores
		int scan_extglob_body(t_lexer *lexer, t_text *out, int start_line) {
			return (copy_balanced(lexer, out, '(', ')', 0, start_line));
		}

	#pragma endregion

	#pragma region "Arithmetic"

		// $((...)) y ((...)). Devuelve 1 si un ')' sin pareja no va seguido de otro ')':
		// entonces no era aritmética, sino $( o ( seguido de un subshell
		int scan_arithmetic_body(t_lexer *lexer, t_text *out, int start_line) {
			int depth = 0;

			while (1) {
				int c = lex_peek(lexer);
				if (c == LEX_END) return (eof_error(lexer, ")", start_line));

				int error = 0;
				if (c == '\\')			copy_escape(lexer, out);
				else if (c == '\'')		error = copy_single(lexer, out);
				else if (c == '"')		error = copy_double(lexer, out);
				else if (c == '`')		error = copy_backtick(lexer, out);
				else if (c == '$')		error = copy_dollar(lexer, out);
				else if (c == '(')		{ depth++; take(lexer, out); }
				else if (c == ')' && depth) { depth--; take(lexer, out); }
				else if (c == ')') {
					if (lex_peek_at(lexer, 1) != ')') return (1);
					lex_advance(lexer);
					lex_take(lexer);
					return (0);
				}
				else take(lexer, out);
				if (error) return (-1);
			}
		}

	#pragma endregion

	#pragma region "Backtick"

		// `...`. La barra invertida solo escapa $, ` y \, y también " dentro de comillas dobles.
		// El resultado es el comando que se volverá a analizar
		int scan_backtick_body(t_lexer *lexer, t_text *out, int in_double_quotes, int start_line) {
			while (1) {
				int c = lex_peek(lexer);
				if (c == LEX_END) return (eof_error(lexer, "`", start_line));

				lex_advance(lexer);
				if (c == '`') return (0);
				if (c != '\\') {
					text_append_char(out, c);
					continue;
				}

				int next = lex_peek_raw(lexer);
				if (next == '$' || next == '`' || next == '\\' || (in_double_quotes && next == '"')) {
					text_append_char(out, lex_advance(lexer));
					continue;
				}
				text_append_char(out, '\\');
			}
		}

	#pragma endregion

	#pragma region "ANSI-C"

		#pragma region "Hex Value"

			static int hex_value(int c) {
				if (c >= '0' && c <= '9') return (c - '0');
				if (c >= 'a' && c <= 'f') return (c - 'a' + 10);
				if (c >= 'A' && c <= 'F') return (c - 'A' + 10);
				return (-1);
			}

		#pragma endregion

		#pragma region "UTF-8"

			static void append_utf8(t_text *out, unsigned long code) {
				if (code < 0x80) {
					text_append_char(out, code);
				} else if (code < 0x800) {
					text_append_char(out, 0xC0 | (code >> 6));
					text_append_char(out, 0x80 | (code & 0x3F));
				} else if (code < 0x10000) {
					text_append_char(out, 0xE0 | (code >> 12));
					text_append_char(out, 0x80 | ((code >> 6) & 0x3F));
					text_append_char(out, 0x80 | (code & 0x3F));
				} else {
					text_append_char(out, 0xF0 | (code >> 18));
					text_append_char(out, 0x80 | ((code >> 12) & 0x3F));
					text_append_char(out, 0x80 | ((code >> 6) & 0x3F));
					text_append_char(out, 0x80 | (code & 0x3F));
				}
			}

		#pragma endregion

		#pragma region "Number"

			// Lee hasta max_digits cifras en la base dada. Devuelve el número de cifras leídas
			static int read_number(t_lexer *lexer, int base, int max_digits, unsigned long *value) {
				int digits = 0;

				*value = 0;
				while (digits < max_digits) {
					int digit = hex_value(lex_peek_raw(lexer));
					if (digit < 0 || digit >= base) break;

					*value = *value * base + digit;
					lex_advance(lexer);
					digits++;
				}

				return (digits);
			}

		#pragma endregion

		#pragma region "Escape"

			// Traduce un escape de $'...'. La barra invertida ya se ha consumido
			static void ansi_escape(t_lexer *lexer, t_text *out) {
				static const char simple_from[] = "abeEfnrtv\\'\"?";
				static const char simple_to[] = "\a\b\033\033\f\n\r\t\v\\'\"?";
				unsigned long	value;
				int				c = lex_peek_raw(lexer);
				const char		*simple = NULL;

				if (c > 0) simple = strchr(simple_from, c);
				if (simple && c) {
					lex_advance(lexer);
					text_append_char(out, simple_to[simple - simple_from]);
				} else if (c >= '0' && c <= '7') {
					read_number(lexer, 8, 3, &value);
					text_append_char(out, value & 0xFF);
				} else if (c == 'x') {
					lex_advance(lexer);
					if (read_number(lexer, 16, 2, &value))	text_append_char(out, value);
					else									text_append(out, "\\x", 2);
				} else if (c == 'u' || c == 'U') {
					int max_digits = 8;
					if (c == 'u') max_digits = 4;

					lex_advance(lexer);
					if (read_number(lexer, 16, max_digits, &value))	append_utf8(out, value);
					else											{ text_append_char(out, '\\'); text_append_char(out, c); }
				} else if (c == 'c') {
					lex_advance(lexer);
					int control = lex_peek_raw(lexer);
					if (control == LEX_END) { text_append(out, "\\c", 2); return; }
					lex_advance(lexer);
					if (control == '?')	text_append_char(out, 127);
					else				text_append_char(out, control & 0x1F);
				} else {
					text_append_char(out, '\\');
				}
			}

		#pragma endregion

		#pragma region "Body"

			// $'...', ya decodificado. Como en bash, un \0 corta la cadena
			int scan_ansi_body(t_lexer *lexer, t_text *out, int start_line) {
				size_t cut = (size_t)-1;

				while (1) {
					int c = lex_peek_raw(lexer);
					if (c == LEX_END) return (eof_error(lexer, "'", start_line));

					lex_advance(lexer);
					if (c == '\'') break;

					size_t before = out->len;
					if (c == '\\')	ansi_escape(lexer, out);
					else			text_append_char(out, c);

					char *nul = memchr(out->value + before, '\0', out->len - before);
					if (cut == (size_t)-1 && nul) cut = nul - out->value;
				}

				if (cut != (size_t)-1) {
					out->len = cut;
					out->value[cut] = '\0';
				}
				return (0);
			}

		#pragma endregion

	#pragma endregion

#pragma endregion
