#pragma region "Includes"

	#include "parser/lexer.h"
	#include "internal/alias.h"
	#include "internal/shell.h"

	#include <ctype.h>
	#include <limits.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Initialize"

	#pragma region "Init"

		// first_line pasa a ser del lexer. read_line da las líneas siguientes cuando hacen falta
		void lexer_init(t_lexer *lexer, char *first_line, t_read_line read_line, void *context, int interactive) {
			memset(lexer, 0, sizeof(t_lexer));
			lexer->read_line = read_line;
			lexer->context = context;
			lexer->interactive = interactive;
			lexer->line = 1;
			lexer->last_type = TOKEN_NEWLINE;
			lexer->before_last_type = TOKEN_NEWLINE;
			lexer->third_last_type = TOKEN_NEWLINE;
			lexer->command_position = 1;

			if (first_line && *first_line) {
				t_input *input = lex_alloc(sizeof(t_input));
				input->value = first_line;
				input->len = strlen(first_line);
				input->position = 0;
				input->alias = NULL;
				input->alias_blank = 0;
				input->replay = 0;
				input->next = NULL;
				lexer->input = input;
			} else {
				free(first_line);
			}
		}

	#pragma endregion

	#pragma region "Free"

		void lexer_free(t_lexer *lexer) {
			while (lexer->input) {
				t_input *next = lexer->input->next;
				free(lexer->input->value);
				free(lexer->input->alias);
				free(lexer->input);
				lexer->input = next;
			}

			lex_drop_heredocs(&lexer->heredocs);
			heredoc_tail_release(lexer->closed_bodies);
			lexer->closed_bodies = NULL;
			text_free(&lexer->record);
			text_free(&lexer->line_text);
			free(lexer->error);
			lexer->error = NULL;
		}

	#pragma endregion

#pragma endregion

#pragma region "Classify"

	#pragma region "Plain Word"

		// Texto de una palabra que es un único literal sin comillas ni expansiones, o NULL
		static const char *plain_text(const t_token *token) {
			const t_part *part = token->parts;

			if (token->flags & TOKEN_FLAG_QUOTED) return (NULL);
			if (!part || part->next || part->type != PART_LITERAL || part->quote != QUOTE_NONE) return (NULL);
			return (part->value);
		}

	#pragma endregion

	#pragma region "IO Number"

		// {nombre} o {nombre[índice]}, como legal_identifier y valid_array_reference de bash: el
		// índice no vacío, con sus corchetes equilibrados, y el ] que lo cierra justo antes de }
		static int is_fd_variable(const char *text) {
			size_t len = strlen(text);
			if (len < 3 || text[0] != '{' || text[len - 1] != '}') return (0);
			if (!isalpha((unsigned char)text[1]) && text[1] != '_') return (0);

			size_t i = 2;
			while (i < len - 1 && (isalnum((unsigned char)text[i]) || text[i] == '_')) i++;
			if (i == len - 1) return (1);
			if (text[i] != '[' || text[len - 2] != ']' || i + 1 >= len - 2) return (0);

			int depth = 0;
			for (size_t j = i; j < len - 1; ++j) {
				if (text[j] == '[') depth++;
				if (text[j] == ']' && --depth == 0) return (j == len - 2);
			}
			return (0);
		}

		// 2 en 2>f y {fd} en {fd}>f, solo pegados a < o >. Un número que no cabe en un int
		// es una palabra, como en bash. El índice de {a[$i]} puede llevar expansiones: se mira
		// el texto original de la palabra, sin comillas
		static t_token_type io_type(t_lexer *lexer, const t_token *token, const char *text) {
			int next = lex_peek(lexer);
			if (lexer->redirect_target || (next != '<' && next != '>')) return (TOKEN_WORD);

			if (text) {
				size_t	i = 0;
				long	value = 0;
				while (isdigit((unsigned char)text[i]) && value <= INT_MAX) value = value * 10 + (text[i++] - '0');
				if (i && !text[i] && value <= INT_MAX) return (TOKEN_IO_NUMBER);
			}

			if (token->flags & TOKEN_FLAG_QUOTED) return (TOKEN_WORD);
			if (!text && !strchr(token->text, '[')) return (TOKEN_WORD);
			if (is_fd_variable(token->text)) return (TOKEN_IO_VARNAME);
			return (TOKEN_WORD);
		}

	#pragma endregion

	#pragma region "Assignment"

		// nombre=, nombre+= y nombre[índice]= al principio de la palabra, sin comillas en el nombre.
		// Devuelve la posición del '=', o -1 si no es una asignación
		int lex_assignment_end(const char *text) {
			size_t i = 0;

			if (!isalpha((unsigned char)text[0]) && text[0] != '_') return (-1);
			while (isalnum((unsigned char)text[i]) || text[i] == '_') i++;

			// Como skipsubscript de bash: los corchetes entre comillas o tras \\ no cuentan
			if (text[i] == '[') {
				int depth = 0;
				while (text[i]) {
					char c = text[i];
					if (c == '\\' && text[i + 1]) i++;
					else if (c == '\'' || c == '"') {
						for (i++; text[i] && text[i] != c; ++i)
							if (c == '"' && text[i] == '\\' && text[i + 1]) i++;
						if (!text[i]) return (-1);
					}
					else if (c == '[') depth++;
					else if (c == ']' && --depth == 0) break;
					i++;
				}
				if (text[i] != ']') return (-1);
				i++;
			}

			if (text[i] == '+') i++;
			if (text[i] != '=') return (-1);
			return ((int)i);
		}

		static int is_assignment(const char *text) {
			return (lex_assignment_end(text) >= 0);
		}

	#pragma endregion

	#pragma region "Reserved"

		typedef struct s_reserved {
			const char		*word;
			t_token_type	type;
		} t_reserved;

		static const t_reserved g_reserved[] = {
			{ "if", TOKEN_IF },				{ "then", TOKEN_THEN },			{ "else", TOKEN_ELSE },
			{ "elif", TOKEN_ELIF },			{ "fi", TOKEN_FI },				{ "do", TOKEN_DO },
			{ "done", TOKEN_DONE },			{ "case", TOKEN_CASE },			{ "esac", TOKEN_ESAC },
			{ "while", TOKEN_WHILE },		{ "until", TOKEN_UNTIL },		{ "for", TOKEN_FOR },
			{ "select", TOKEN_SELECT },		{ "in", TOKEN_IN },				{ "function", TOKEN_FUNCTION },
			{ "time", TOKEN_TIME },			{ "coproc", TOKEN_COPROC },		{ "{", TOKEN_LBRACE },
			{ "}", TOKEN_RBRACE },			{ "!", TOKEN_BANG },			{ "[[", TOKEN_DLBRACKET },
			{ NULL, TOKEN_WORD },
		};

		// Reservadas que empiezan un compuesto: tras coproc nombre lo son aunque sea la tercera palabra
		static int opens_compound(t_token_type type) {
			switch (type) {
				case TOKEN_LBRACE: case TOKEN_IF: case TOKEN_WHILE: case TOKEN_UNTIL: case TOKEN_FOR:
				case TOKEN_SELECT: case TOKEN_CASE: case TOKEN_DLBRACKET:
					return (1);
				default:
					return (0);
			}
		}

		static t_token_type reserved_lookup(const char *text) {
			for (int i = 0; g_reserved[i].word; ++i) {
				if (!strcmp(g_reserved[i].word, text)) return (g_reserved[i].type);
			}

			return (TOKEN_WORD);
		}

		// Para type y command -v. ]] solo cierra [[, pero bash también la cuenta
		int lex_is_reserved(const char *word) {
			if (!word) return (0);
			return (reserved_lookup(word) != TOKEN_WORD || !strcmp(word, "]]"));
		}

		// Una palabra reservada solo lo es como primera palabra de un comando, sin asignaciones ni
		// redirecciones delante. Además, in y do valen como tercera palabra de for, select y case,
		// cualquiera vale como cuerpo de function nombre, y en los patrones de case solo esac es reservada
		static t_token_type reserved_type(t_lexer *lexer, const char *text) {
			if (!text || lexer->redirect_target) return (TOKEN_WORD);

			t_token_type type = reserved_lookup(text);
			if (type == TOKEN_WORD) return (TOKEN_WORD);

			int third_word = (lexer->last_type == TOKEN_WORD);
			int after_name = (lexer->before_last_type == TOKEN_FOR || lexer->before_last_type == TOKEN_SELECT);

			if (lexer->case_pattern && type == TOKEN_ESAC)	return (TOKEN_ESAC);
			if (lexer->case_pattern)				return (TOKEN_WORD);
			if (type == TOKEN_IN && third_word && (after_name || lexer->before_last_type == TOKEN_CASE)) return (TOKEN_IN);
			if (type == TOKEN_DO && third_word && after_name)	return (TOKEN_DO);
			if (third_word && lexer->before_last_type == TOKEN_FUNCTION && type != TOKEN_IN)	return (type);
			if (third_word && lexer->before_last_type == TOKEN_COPROC && opens_compound(type))	return (type);

			// for (( ... )) do y for (( ... )) {
			int after_arith_for = (lexer->last_type == TOKEN_ARITH_COMMAND && lexer->before_last_type == TOKEN_FOR);
			if (after_arith_for && (type == TOKEN_DO || type == TOKEN_LBRACE))	return (type);
			if (type == TOKEN_IN)					return (TOKEN_WORD);
			// Como time_command_acceptable de bash: a | time cmd ejecuta el programa time
			if (type == TOKEN_TIME && lexer->after_pipe)	return (TOKEN_WORD);
			if (lexer->command_position && !lexer->prefix_seen)	return (type);

			return (TOKEN_WORD);
		}

	#pragma endregion

	#pragma region "Alias"

		// Devuelve 1 si la palabra era un alias y su valor ya está en la entrada
		static int expand_alias(t_lexer *lexer, const char *text) {
			if (!text || !shell.options.expand_aliases) return (0);
			if (lexer->redirect_target || lexer->case_pattern) return (0);
			if (!lexer->command_position && !lexer->alias_next) return (0);
			if (lex_alias_active(lexer, text)) return (0);

			const char *value = alias_get_value(text);
			if (!value) return (0);

			lex_push_alias(lexer, text, value);
			lexer->alias_next = 0;
			return (1);
		}

	#pragma endregion

#pragma endregion

#pragma region "Position"

	// Comandos cuyos argumentos nombre=(...) son asignaciones de arrays
	static int is_declaration(const t_token *token) {
		static const char *names[] = { "declare", "typeset", "local", "export", "readonly", NULL };
		const char *text = plain_text(token);

		if (!text) return (0);
		for (int i = 0; names[i]; ++i) {
			if (!strcmp(text, names[i])) return (1);
		}
		return (0);
	}

	// time -p, time -- y time -p --: la palabra siguiente sigue en posición de comando, así que
	// time -p ! cmd niega y time -- time es otra vez la reservada, como en bash. Se mira cuando
	// el token ya está en last_type
	static int is_time_option(const t_lexer *lexer, const t_token *token) {
		const char *text = plain_text(token);

		if (!text || !lexer->command_position || lexer->prefix_seen) return (0);
		if (lexer->before_last_type == TOKEN_TIME) return (!strcmp(text, "-p") || !strcmp(text, "--"));
		if (lexer->third_last_type == TOKEN_TIME && lexer->before_last_type == TOKEN_WORD) return (!strcmp(text, "--"));
		return (0);
	}

	// Actualiza lo que puede ser la siguiente palabra a partir del token que se acaba de leer
	static void update_position(t_lexer *lexer, const t_token *token) {
		t_token_type type = token->type;
		int after_case = (type == TOKEN_IN && lexer->before_last_type == TOKEN_CASE);

		// Como en bash, time sigue sin ser reservada tras un salto de línea, pero no tras dos
		if (type == TOKEN_PIPE || type == TOKEN_PIPE_AMP)			lexer->after_pipe = 1;
		else if (type == TOKEN_NEWLINE && lexer->after_pipe == 1)	lexer->after_pipe = 2;
		else														lexer->after_pipe = 0;

		if (type != TOKEN_IO_NUMBER && type != TOKEN_IO_VARNAME) {
			lexer->third_last_type = lexer->before_last_type;
			lexer->before_last_type = lexer->last_type;
			lexer->last_type = type;
		}

		switch (type) {
			case TOKEN_WORD:
				lexer->alias_next = 0;
				if (is_time_option(lexer, token)) return;
				if (lexer->redirect_target) {
					lexer->redirect_target = 0;
					if (lexer->command_position) lexer->prefix_seen = 1;
				} else if (lexer->command_position && (token->flags & TOKEN_FLAG_ASSIGNMENT)) {
					lexer->prefix_seen = 1;
				} else {
					if (lexer->command_position) lexer->declaration = is_declaration(token);
					lexer->command_position = 0;
					lexer->prefix_seen = 0;
				}
				return;

			case TOKEN_IO_NUMBER: case TOKEN_IO_VARNAME:
				return;

			case TOKEN_LESS: case TOKEN_GREAT: case TOKEN_DGREAT: case TOKEN_CLOBBER: case TOKEN_LESSGREAT:
			case TOKEN_DLESS: case TOKEN_DLESSDASH: case TOKEN_TLESS: case TOKEN_LESSAND: case TOKEN_GREATAND:
			case TOKEN_AND_GREAT: case TOKEN_AND_DGREAT:
				lexer->redirect_target = 1;
				return;

			// En los patrones de case, ( y | no cambian de contexto y ) da paso a los comandos
			case TOKEN_LPAREN: case TOKEN_PIPE: case TOKEN_NEWLINE:
				if (lexer->case_pattern) return;
				break;
			case TOKEN_RPAREN:
				lexer->case_pattern = 0;
				break;
			case TOKEN_DSEMI: case TOKEN_SEMI_AMP: case TOKEN_DSEMI_AMP:
				lexer->case_pattern = 1;
				break;
			case TOKEN_IN:
				if (after_case) lexer->case_pattern = 1;
				lexer->command_position = 0;
				return;
			case TOKEN_ESAC:
				lexer->case_pattern = 0;
				lexer->command_position = 0;
				return;

			// Detrás de estas palabras viene un nombre, una palabra o un operador, no un comando
			case TOKEN_FI: case TOKEN_DONE: case TOKEN_RBRACE: case TOKEN_DRBRACKET: case TOKEN_ARITH_COMMAND:
			case TOKEN_CASE: case TOKEN_FOR: case TOKEN_SELECT: case TOKEN_FUNCTION:
				lexer->command_position = 0;
				lexer->prefix_seen = 0;
				return;

			default:
				break;
		}

		lexer->command_position = 1;
		lexer->prefix_seen = 0;
		lexer->declaration = 0;
	}

#pragma endregion

#pragma region "Conditional"

	// [[ ]] lo activa el parser al leer [[ y lo quita al leer ]]. Dentro no hay posición de comando
	void lex_set_conditional(t_lexer *lexer, int enabled) {
		lexer->conditional = enabled;
		lexer->cond_pattern = 0;
		lexer->cond_regex = 0;
		if (enabled) lexer->command_position = 0;
	}

#pragma endregion

#pragma region "Next"

	#pragma region "Skip"

		// Blancos y comentarios entre tokens. El comentario llega hasta el salto de línea, que no
		// consume, y en él no hay continuaciones
		static void skip_blanks_and_comments(t_lexer *lexer) {
			int comments = (!lexer->interactive || shell.options.interactive_comments);

			while (1) {
				int c = lex_peek(lexer);
				if (c == ' ' || c == '\t') {
					lex_advance(lexer);
					continue;
				}
				if (c != '#' || !comments) return;

				lexer->comment_seen = 1;
				while ((c = lex_peek_raw(lexer)) != '\n' && c != LEX_END)
					lex_advance(lexer);
			}
		}

	#pragma endregion

	#pragma region "Arithmetic Command"

		// (( expr )) en posición de comando. Si no cierra como )), lo leído vuelve a la entrada
		// y queda un ( seguido de un subshell: ((echo a); (echo b))
		static t_token *arithmetic_command(t_lexer *lexer, int *failed) {
			t_text		content = {0};
			int			line = lexer->line;
			t_lex_mark	mark = lex_mark(lexer);

			*failed = 0;
			lex_take(lexer);
			lex_take(lexer);

			int result = scan_arithmetic_body(lexer, &content, line);
			if (result < 0) {
				*failed = 1;
				return (text_free(&content), NULL);
			}
			if (result > 0) {
				text_free(&content);
				lex_unread(lexer, mark);
				return (NULL);
			}

			size_t	len = content.len;
			t_part	*part = lex_alloc(sizeof(t_part));
			memset(part, 0, sizeof(t_part));
			part->type = PART_ARITHMETIC;
			part->quote = QUOTE_NONE;
			part->value = text_take(&content);
			part->len = len;
			part->next = NULL;

			t_token *token = token_new(lexer, TOKEN_ARITH_COMMAND, line);
			token->parts = part;
			return (token);
		}

	#pragma endregion

	#pragma region "Error Token"

		static t_token *error_token(t_lexer *lexer) {
			text_free(&lexer->record);

			t_token *token = token_new(lexer, TOKEN_ERROR, lexer->error_line);
			free(token->text);
			token->text = lexer->error;
			lexer->error = NULL;

			return (token);
		}

	#pragma endregion

	#pragma region "Read Token"

		static t_token *read_token(t_lexer *lexer) {
			int c = lex_peek(lexer);
			int failed = 0;

			// Si la entrada no acaba en '\n', bash da antes un salto de línea: echo > falla
			// en `newline' y el final de la entrada cuenta como una línea más
			if (c == LEX_END && lexer->input_read && !lexer->ends_in_newline && !lexer->virtual_newline) {
				lexer->virtual_newline = 1;
				lexer->ends_in_newline = 1;
				text_append_char(&lexer->record, '\n');
				return (token_new(lexer, TOKEN_NEWLINE, lexer->line++));
			}
			if (c == LEX_END) return (token_new(lexer, TOKEN_EOF, lexer->line));

			t_token *token = NULL;
			// (( en posición de comando, en for (( y en coproc nombre ((
			int arithmetic = (c == '(' && !lexer->conditional && lex_peek_at(lexer, 1) == '(');
			int position = (lexer->command_position && !lexer->prefix_seen && !lexer->case_pattern);
			int after_for = (lexer->last_type == TOKEN_FOR);
			int after_coproc = (lexer->last_type == TOKEN_WORD && lexer->before_last_type == TOKEN_COPROC);
			if (arithmetic && (position || after_for || after_coproc)) {
				lexer->nesting++;
				token = arithmetic_command(lexer, &failed);
				lexer->nesting--;
			}

			// El patrón de =~ puede empezar por ( o |, que ahí son parte de la palabra
			int regex_start = (lexer->cond_regex && (c == '(' || c == '|'));
			if (!token && !failed && !regex_start) token = lex_operator(lexer);
			if (!token && !failed) token = lex_word(lexer);

			return (token);
		}

	#pragma endregion

	#pragma region "Next"

		// Devuelve el siguiente token. Los alias se sustituyen aquí mismo: su valor se mete en
		// la entrada y se sigue leyendo
		t_token *lexer_next(t_lexer *lexer) {
			lexer->heredoc_end_line = 0;
			while (1) {
				skip_blanks_and_comments(lexer);

				lexer->record.len = 0;
				lexer->recording = 1;
				t_token *token = read_token(lexer);
				lexer->recording = 0;

				if (!token) return (error_token(lexer));

				// En [[ ]] y en el patrón siguiente no hay descriptores, reservadas ni alias
				lexer->cond_pattern = 0;
				lexer->cond_regex = 0;
				if (lexer->conditional) {
					update_position(lexer, token);
					lexer->command_position = 0;
					return (token);
				}

				if (token->type == TOKEN_WORD) {
					const char *text = plain_text(token);
					t_token_type type = io_type(lexer, token, text);

					if (type == TOKEN_WORD) type = reserved_type(lexer, text);
					if (type == TOKEN_WORD && expand_alias(lexer, text)) {
						token_free(token);
						continue;
					}
					if (type == TOKEN_WORD && !lexer->redirect_target && is_assignment(token->text)) {
						if (lexer->command_position)	token->flags |= TOKEN_FLAG_ASSIGNMENT;
						else							token->flags |= TOKEN_FLAG_KEYWORD;
					}
					token->type = type;
				}

				update_position(lexer, token);
				if (token->type == TOKEN_NEWLINE && lexer->heredocs) lex_read_heredocs(lexer);
				return (token);
			}
		}

	#pragma endregion

#pragma endregion
