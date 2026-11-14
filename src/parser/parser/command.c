#pragma region "Includes"

	#include "parser/parser.h"

	#include <ctype.h>
	#include <limits.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Redirections"

	#pragma region "Is Redirection"

		static int is_redirection_operator(t_token_type type) {
			return (type >= TOKEN_LESS && type <= TOKEN_AND_DGREAT);
		}

		static int starts_redirection(t_token_type type) {
			return (type == TOKEN_IO_NUMBER || type == TOKEN_IO_VARNAME || is_redirection_operator(type));
		}

	#pragma endregion

	#pragma region "Type"

		static t_redir_type redirection_type(t_token_type type) {
			switch (type) {
				case TOKEN_LESS:		return (REDIR_IN);
				case TOKEN_GREAT:		return (REDIR_OUT);
				case TOKEN_DGREAT:		return (REDIR_APPEND);
				case TOKEN_CLOBBER:		return (REDIR_CLOBBER);
				case TOKEN_LESSGREAT:	return (REDIR_IN_OUT);
				case TOKEN_DLESS:
				case TOKEN_DLESSDASH:	return (REDIR_HEREDOC);
				case TOKEN_TLESS:		return (REDIR_HERESTRING);
				case TOKEN_LESSAND:		return (REDIR_DUP_IN);
				case TOKEN_GREATAND:	return (REDIR_DUP_OUT);
				case TOKEN_AND_GREAT:	return (REDIR_OUT_ALL);
				default:				return (REDIR_APPEND_ALL);
			}
		}

	#pragma endregion

	#pragma region "Number"

		// Lee un número de descriptor. Devuelve -1 si no es un número que quepa en un int
		static int parse_fd(const char *text, size_t len) {
			long value = 0;

			if (!len) return (-1);
			for (size_t i = 0; i < len; ++i) {
				if (!isdigit((unsigned char)text[i])) return (-1);
				value = value * 10 + (text[i] - '0');
				if (value > INT_MAX) return (-1);
			}

			return ((int)value);
		}

	#pragma endregion

	#pragma region "Duplication"

		// Destino de <& y >&: m, - o m- si es un literal sin comillas. Cualquier otra cosa se decide
		// al ejecutar, después de expandirla. >&palabra sin descriptor delante equivale a &>palabra
		static void classify_duplication(t_redir *redir) {
			const t_word	*target = redir->target;
			const t_part	*part = target->parts;
			int				plain = (part && !part->next && part->type == PART_LITERAL && part->quote == QUOTE_NONE);

			redir->dup_kind = DUP_WORD;
			if (!plain || (target->flags & TOKEN_FLAG_QUOTED)) return;

			const char	*text = part->value;
			size_t		len = part->len;

			if (!strcmp(text, "-")) {
				redir->dup_kind = DUP_CLOSE;
			} else if (parse_fd(text, len) >= 0) {
				redir->dup_kind = DUP_FD;
				redir->dup_fd = parse_fd(text, len);
			} else if (len > 1 && text[len - 1] == '-' && parse_fd(text, len - 1) >= 0) {
				redir->dup_kind = DUP_MOVE;
				redir->dup_fd = parse_fd(text, len - 1);
			} else if (redir->type == REDIR_DUP_OUT && redir->fd < 0 && !redir->fd_variable) {
				redir->type = REDIR_OUT_ALL;
			}
		}

	#pragma endregion

	#pragma region "Heredoc"

		// El cuerpo lo lee el lexer al llegar al siguiente salto de línea
		static t_heredoc *heredoc_new(t_parser *parser, const t_redir *redir, t_token_type operator) {
			t_heredoc *heredoc = lex_alloc(sizeof(t_heredoc));

			heredoc->delimiter = heredoc_delimiter(redir->target->text);
			heredoc->body = lex_strdup("");
			heredoc->strip_tabs = (operator == TOKEN_DLESSDASH);
			heredoc->expand = !(redir->target->flags & TOKEN_FLAG_QUOTED);
			heredoc->line = redir->line;
			lex_add_heredoc(&parser->lexer, heredoc, redir->target->text);

			return (heredoc);
		}

	#pragma endregion

	#pragma region "Redirection"

		// [n] o {var}, el operador y su palabra
		static t_redir *parse_redirection(t_parser *parser) {
			t_redir *redir = lex_alloc(sizeof(t_redir));
			memset(redir, 0, sizeof(t_redir));
			redir->fd = -1;
			redir->line = parser_peek(parser)->line;

			t_token *token = parser_peek(parser);
			if (token->type == TOKEN_IO_NUMBER) {
				redir->fd = parse_fd(token->text, strlen(token->text));
				parser_skip(parser);
			} else if (token->type == TOKEN_IO_VARNAME) {
				size_t len = strlen(token->text);
				redir->fd_variable = lex_alloc(len - 1);
				memcpy(redir->fd_variable, token->text + 1, len - 2);
				redir->fd_variable[len - 2] = '\0';
				parser_skip(parser);
			}

			t_token_type operator = parser_peek_type(parser);
			if (!is_redirection_operator(operator)) return (redir_free(redir), parser_error(parser));
			parser_skip(parser);
			redir->type = redirection_type(operator);

			if (parser_peek_type(parser) != TOKEN_WORD) return (redir_free(redir), parser_error(parser));
			t_token *target = parser_take(parser);
			redir->target = word_from_token(target);
			token_free(target);

			if (redir->type == REDIR_DUP_IN || redir->type == REDIR_DUP_OUT) classify_duplication(redir);
			if (redir->type == REDIR_HEREDOC) redir->heredoc = heredoc_new(parser, redir, operator);

			return (redir);
		}

	#pragma endregion

	#pragma region "Redirections"

		// Añade al final de la lista todas las redirecciones seguidas. Devuelve -1 si hay un error
		int parse_redirections(t_parser *parser, t_redir **redirs) {
			t_redir *tail = *redirs;
			while (tail && tail->next) tail = tail->next;

			while (starts_redirection(parser_peek_type(parser))) {
				t_redir *redir = parse_redirection(parser);
				if (!redir) return (-1);

				if (tail)	tail->next = redir;
				else		*redirs = redir;
				tail = redir;
			}

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Function"

	#pragma region "Body"

		// El cuerpo de una función es un compuesto, que puede ir tras saltos de línea
		static t_node *function_body(t_parser *parser, t_node *function) {
			parser_skip_newlines(parser);
			if (!starts_compound(parser_peek_type(parser))) return (node_free(function), parser_error(parser));

			function->function.body = parse_compound_command(parser);
			if (!function->function.body) return (node_free(function), NULL);

			return (function);
		}

	#pragma endregion

	#pragma region "Definition"

		// nombre ( ) compuesto. El nombre ya se ha leído como primera palabra de un comando simple
		static t_node *parse_function_definition(t_parser *parser, t_node *simple) {
			t_node *function = node_new(NODE_FUNCTION, simple->line);

			function->function.name = simple->simple.words->text;
			simple->simple.words->text = NULL;
			node_free(simple);

			parser_skip(parser);
			if (parser_peek_type(parser) != TOKEN_RPAREN) return (node_free(function), parser_error(parser));
			parser_skip(parser);

			return (function_body(parser, function));
		}

	#pragma endregion

	#pragma region "Keyword"

		// function nombre [()] compuesto. Si el ( no va seguido de ), es el subshell del cuerpo:
		// function f ( echo f )
		static t_node *parse_function_keyword(t_parser *parser) {
			t_node *function = node_new(NODE_FUNCTION, parser_peek(parser)->line);
			parser_skip(parser);

			if (parser_peek_type(parser) != TOKEN_WORD) return (node_free(function), parser_error(parser));
			t_token *name = parser_take(parser);
			function->function.name = name->text;
			name->text = NULL;
			token_free(name);

			if (parser_peek_type(parser) == TOKEN_LPAREN) {
				parser_skip(parser);
				if (parser_peek_type(parser) != TOKEN_RPAREN) {
					function->function.body = parse_grouping(parser, NODE_SUBSHELL, TOKEN_RPAREN, 1);
					if (!function->function.body) return (node_free(function), NULL);
					if (parse_redirections(parser, &function->function.body->redirs)) return (node_free(function), NULL);
					return (function);
				}
				parser_skip(parser);
			}

			return (function_body(parser, function));
		}

	#pragma endregion

#pragma endregion

#pragma region "Simple Command"

	#pragma region "Simple Command"

		// Asignaciones, palabras y redirecciones en cualquier orden. Las asignaciones solo cuentan
		// antes de la primera palabra; el lexer ya las ha marcado. first es una primera palabra
		// ya leída, como tras coproc, o NULL. Cada lista guarda dónde acaba, para que una orden
		// con miles de palabras no recorra la lista en cada una
		t_node *parse_simple_command_from(t_parser *parser, t_token *first) {
			int line = 0;
			if (first)	line = first->line;
			else		line = parser_peek(parser)->line;
			t_node *node = node_new(NODE_SIMPLE, line);
			t_word **assigns_tail = &node->simple.assigns;
			t_word **words_tail = &node->simple.words;

			while (1) {
				t_token *token = first;
				first = NULL;

				if (!token) {
					t_token_type type = parser_peek_type(parser);

					if (starts_redirection(type)) {
						if (parse_redirections(parser, &node->redirs)) return (node_free(node), NULL);
						continue;
					}
					if (type != TOKEN_WORD) break;
					token = parser_take(parser);
				}

				t_word	*word = word_from_token(token);
				token_free(token);

				if (!node->simple.words && (word->flags & TOKEN_FLAG_ASSIGNMENT)) {
					*assigns_tail = word;
					assigns_tail = &word->next;
					continue;
				}
				*words_tail = word;
				words_tail = &word->next;

				// Una sola palabra seguida de ( empieza la definición de una función
				int only_name = (!node->simple.words->next && !node->simple.assigns && !node->redirs);
				if (only_name && parser_peek_type(parser) == TOKEN_LPAREN) return (parse_function_definition(parser, node));
			}

			if (!node->simple.assigns && !node->simple.words && !node->redirs) return (node_free(node), parser_error(parser));
			return (node);
		}

		t_node *parse_simple_command(t_parser *parser) {
			return (parse_simple_command_from(parser, NULL));
		}

	#pragma endregion

#pragma endregion

#pragma region "Coproc"

	// coproc [nombre] compuesto o coproc comando simple. La palabra que sigue es el nombre solo si
	// detrás viene un compuesto; si no, es el principio del comando
	t_node *parse_coproc(t_parser *parser) {
		t_node *node = node_new(NODE_COPROC, parser_peek(parser)->line);
		parser_skip(parser);

		t_token_type type = parser_peek_type(parser);
		if (starts_compound(type)) {
			node->coproc.body = parse_compound_command(parser);
		} else if (type == TOKEN_WORD) {
			t_token *first = parser_take(parser);

			if (starts_compound(parser_peek_type(parser))) {
				node->coproc.name = first->text;
				first->text = NULL;
				token_free(first);
				node->coproc.body = parse_compound_command(parser);
			} else {
				node->coproc.body = parse_simple_command_from(parser, first);
			}
		} else {
			node->coproc.body = parse_simple_command(parser);
		}

		if (!node->coproc.body) return (node_free(node), NULL);
		return (node);
	}

#pragma endregion

#pragma endregion

#pragma region "Command"

	// Un compuesto con sus redirecciones, una función o un comando simple
	t_node *parse_command(t_parser *parser) {
		t_token_type type = parser_peek_type(parser);

		if (type == TOKEN_FUNCTION)		return (parse_function_keyword(parser));
		if (type == TOKEN_COPROC)		return (parse_coproc(parser));
		if (starts_compound(type))		return (parse_compound_command(parser));
		return (parse_simple_command(parser));
	}

#pragma endregion
