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
			if (redir->type == REDIR_HEREDOC) {
				redir->heredoc = lex_alloc(sizeof(t_heredoc));
				redir->heredoc->body = lex_strdup("");
				redir->heredoc->strip_tabs = (operator == TOKEN_DLESSDASH);
				redir->heredoc->expand = !(redir->target->flags & TOKEN_FLAG_QUOTED);
			}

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

#pragma region "Compound"

	#pragma region "Finish"

		// Las redirecciones que siguen a un compuesto son suyas
		static t_node *compound_finish(t_parser *parser, t_node *node) {
			if (parse_redirections(parser, &node->redirs)) return (node_free(node), NULL);
			return (node);
		}

	#pragma endregion

	#pragma region "Subshell And Group"

		// ( lista ) y { lista; }. Con opened, la apertura ya se ha consumido
		static t_node *parse_grouping(t_parser *parser, t_node_type type, t_token_type close, int opened) {
			t_node *node = node_new(type, parser_peek(parser)->line);
			if (!opened) parser_skip(parser);

			node->compound.body = parse_compound_list(parser);
			if (!node->compound.body) return (node_free(node), NULL);
			if (parser_peek_type(parser) != close) return (node_free(node), parser_error(parser));
			parser_skip(parser);

			return (compound_finish(parser, node));
		}

	#pragma endregion

	#pragma region "Arithmetic"

		// (( expresión )). El lexer ya ha separado la expresión
		static t_node *parse_arith_command(t_parser *parser) {
			t_token	*token = parser_take(parser);
			t_node	*node = node_new(NODE_ARITH, token->line);

			node->arith.expression = token->parts->value;
			token->parts->value = NULL;
			token_free(token);

			return (compound_finish(parser, node));
		}

	#pragma endregion

	#pragma region "Starts Compound"

		static int starts_compound(t_token_type type) {
			switch (type) {
				case TOKEN_LPAREN: case TOKEN_LBRACE: case TOKEN_ARITH_COMMAND:
				case TOKEN_IF: case TOKEN_WHILE: case TOKEN_UNTIL: case TOKEN_FOR:
				case TOKEN_SELECT: case TOKEN_CASE: case TOKEN_DLBRACKET:
					return (1);
				default:
					return (0);
			}
		}

	#pragma endregion

	#pragma region "Compound Command"

		static t_node *parse_compound_command(t_parser *parser) {
			switch (parser_peek_type(parser)) {
				case TOKEN_LPAREN:			return (parse_grouping(parser, NODE_SUBSHELL, TOKEN_RPAREN, 0));
				case TOKEN_LBRACE:			return (parse_grouping(parser, NODE_GROUP, TOKEN_RBRACE, 0));
				case TOKEN_ARITH_COMMAND:	return (parse_arith_command(parser));
				default:					return (parser_error(parser));
			}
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
					return (function);
				}
				parser_skip(parser);
			}

			return (function_body(parser, function));
		}

	#pragma endregion

#pragma endregion

#pragma region "Simple Command"

	#pragma region "Append Word"

		static void word_append(t_word **list, t_word *word) {
			t_word **tail = list;
			while (*tail) tail = &(*tail)->next;
			*tail = word;
		}

	#pragma endregion

	#pragma region "Simple Command"

		// Asignaciones, palabras y redirecciones en cualquier orden. Las asignaciones solo cuentan
		// antes de la primera palabra; el lexer ya las ha marcado
		t_node *parse_simple_command(t_parser *parser) {
			t_node *node = node_new(NODE_SIMPLE, parser_peek(parser)->line);

			while (1) {
				t_token_type type = parser_peek_type(parser);

				if (starts_redirection(type)) {
					if (parse_redirections(parser, &node->redirs)) return (node_free(node), NULL);
					continue;
				}
				if (type != TOKEN_WORD) break;

				t_token	*token = parser_take(parser);
				t_word	*word = word_from_token(token);
				token_free(token);

				if (!node->simple.words && (word->flags & TOKEN_FLAG_ASSIGNMENT)) {
					word_append(&node->simple.assigns, word);
					continue;
				}
				word_append(&node->simple.words, word);

				// Una sola palabra seguida de ( empieza la definición de una función
				int only_name = (!node->simple.words->next && !node->simple.assigns && !node->redirs);
				if (only_name && parser_peek_type(parser) == TOKEN_LPAREN) return (parse_function_definition(parser, node));
			}

			if (!node->simple.assigns && !node->simple.words && !node->redirs) return (node_free(node), parser_error(parser));
			return (node);
		}

	#pragma endregion

#pragma endregion

#pragma region "Command"

	// Un compuesto con sus redirecciones, una función o un comando simple
	t_node *parse_command(t_parser *parser) {
		t_token_type type = parser_peek_type(parser);

		if (type == TOKEN_FUNCTION)		return (parse_function_keyword(parser));
		if (starts_compound(type))		return (parse_compound_command(parser));
		return (parse_simple_command(parser));
	}

#pragma endregion
