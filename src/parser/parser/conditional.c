#pragma region "Includes"

	#include "parser/parser.h"

	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Helpers"

	// [[ expresión ]] sigue el descenso recursivo de bash (cond_or, cond_and y cond_term en
	// parse.y), con sus mismos mensajes de error. Dentro, el lexer no reconoce reservadas ni
	// alias, y ]] llega como una palabra

	#pragma region "Is End"

		static int is_cond_end(const t_token *token) {
			return (token->type == TOKEN_WORD && !strcmp(token->text, "]]"));
		}

	#pragma endregion

	#pragma region "Token Name"

		// Texto del token en los mensajes, como error_token_from_token de bash. Una palabra no lo tiene
		static const char *token_name(const t_token *token) {
			if (is_cond_end(token)) return ("]]");

			switch (token->type) {
				case TOKEN_WORD:	return (NULL);
				case TOKEN_NEWLINE:	return ("newline");
				case TOKEN_EOF:		return ("EOF");
				default:			return (token->text);
			}
		}

	#pragma endregion

	#pragma region "Report"

		// Muestra with con el nombre del token o, si no lo tiene, without
		static void report(t_parser *parser, const char *with, const char *without, const t_token *token, int line) {
			const char	*name = token_name(token);
			char		message[512];

			if (name)	snprintf(message, sizeof(message), with, name);
			else		snprintf(message, sizeof(message), "%s", without);
			parser_message(parser, message, line, 0);
		}

	#pragma endregion

	#pragma region "Operators"

		static int is_unary_operator(const char *text) {
			if (text[0] != '-' || !text[1] || text[2]) return (0);
			return (strchr("abcdefghknoprstuvwxzGLNORS", text[1]) != NULL);
		}

		static int is_binary_operator(const char *text) {
			static const char *operators[] = {
				"=", "==", "!=", "=~", "-nt", "-ot", "-ef", "-eq", "-ne", "-lt", "-le", "-gt", "-ge", NULL
			};

			for (int i = 0; operators[i]; ++i) {
				if (!strcmp(text, operators[i])) return (1);
			}
			return (0);
		}

	#pragma endregion

	#pragma region "New"

		static t_cond *cond_new(t_cond_type type, const char *operator) {
			t_cond *cond = lex_alloc(sizeof(t_cond));

			memset(cond, 0, sizeof(t_cond));
			cond->type = type;
			if (operator) cond->operator = lex_strdup(operator);
			return (cond);
		}

		static t_word *take_word(t_parser *parser) {
			t_token	*token = parser_take(parser);
			t_word	*word = word_from_token(token);

			token_free(token);
			return (word);
		}

	#pragma endregion

#pragma endregion

#pragma region "Grammar"

	static t_cond *cond_or(t_parser *parser);

	#pragma region "Group"

		// ( expresión ). Si dentro falla, bash avisa además de que falta el )
		static t_cond *cond_group(t_parser *parser, int line) {
			if (parser->lexer.depth >= LEX_MAX_DEPTH) return (parser_error(parser));
			parser_skip(parser);

			parser->lexer.depth++;
			t_cond	*inner = cond_or(parser);
			t_token	*token = parser_peek(parser);
			parser->lexer.depth--;

			if (!inner) {
				parser_message(parser, "expected `)'", line, 0);
				return (NULL);
			}
			if (token->type != TOKEN_RPAREN) {
				report(parser, "unexpected token `%s', expected `)'", "expected `)'", token, line);
				return (cond_free(inner), NULL);
			}

			parser_skip(parser);
			parser_skip_newlines(parser);
			return (inner);
		}

	#pragma endregion

	#pragma region "Unary"

		// -f palabra
		static t_cond *cond_unary(t_parser *parser) {
			t_token	*token = parser_take(parser);
			t_cond	*cond = cond_new(COND_UNARY, token->text);
			token_free(token);

			token = parser_peek(parser);
			if (token->type == TOKEN_ERROR) return (cond_free(cond), parser_error(parser));
			if (token->type != TOKEN_WORD || is_cond_end(token)) {
				report(parser, "unexpected argument `%s' to conditional unary operator", "unexpected argument to conditional unary operator", token, token->line);
				return (cond_free(cond), NULL);
			}

			cond->left = take_word(parser);
			parser_skip_newlines(parser);
			return (cond);
		}

	#pragma endregion

	#pragma region "Binary"

		// palabra operador palabra. Sin operador delante de ]], &&, || o ), es -n palabra.
		// A la derecha de =, == y != hay un patrón con extglob, y a la derecha de =~ una regex
		static t_cond *cond_binary(t_parser *parser) {
			t_word	*left = take_word(parser);
			t_token	*token = parser_peek(parser);
			t_cond	*cond = NULL;

			if (token->type == TOKEN_ERROR) return (word_free(left), parser_error(parser));
			if (token->type == TOKEN_WORD && !is_cond_end(token) && is_binary_operator(token->text)) {
				cond = cond_new(COND_BINARY, token->text);
				parser->lexer.cond_pattern = (!strcmp(token->text, "=") || !strcmp(token->text, "==") || !strcmp(token->text, "!="));
				parser->lexer.cond_regex = !strcmp(token->text, "=~");
			} else if (token->type == TOKEN_LESS || token->type == TOKEN_GREAT) {
				cond = cond_new(COND_BINARY, token->text);
			} else if (is_cond_end(token) || token->type == TOKEN_AND_IF || token->type == TOKEN_OR_IF || token->type == TOKEN_RPAREN) {
				cond = cond_new(COND_UNARY, "-n");
				cond->left = left;
				return (cond);
			} else {
				report(parser, "unexpected token `%s', conditional binary operator expected", "conditional binary operator expected", token, token->line);
				return (word_free(left), NULL);
			}
			cond->left = left;
			parser_skip(parser);

			token = parser_peek(parser);
			if (token->type == TOKEN_ERROR) return (cond_free(cond), parser_error(parser));
			if (token->type != TOKEN_WORD || is_cond_end(token)) {
				report(parser, "unexpected argument `%s' to conditional binary operator", "unexpected argument to conditional binary operator", token, token->line);
				return (cond_free(cond), NULL);
			}

			cond->right = take_word(parser);
			parser_skip_newlines(parser);
			return (cond);
		}

	#pragma endregion

	#pragma region "Term"

		// ( expresión ), ! término, -f palabra, palabra operador palabra o palabra
		static t_cond *cond_term(t_parser *parser) {
			parser_skip_newlines(parser);

			t_token	*token = parser_peek(parser);
			int		line = token->line;

			if (token->type == TOKEN_ERROR)	return (parser_error(parser));
			if (is_cond_end(token))			return (NULL);
			if (token->type == TOKEN_LPAREN)	return (cond_group(parser, line));

			if (token->type == TOKEN_BANG || (token->type == TOKEN_WORD && !strcmp(token->text, "!"))) {
				if (parser->lexer.depth >= LEX_MAX_DEPTH) return (parser_error(parser));
				parser_skip(parser);

				parser->lexer.depth++;
				t_cond *operand = cond_term(parser);
				parser->lexer.depth--;
				if (!operand) return (NULL);

				t_cond *cond = cond_new(COND_NOT, NULL);
				cond->first = operand;
				return (cond);
			}

			if (token->type == TOKEN_WORD && is_unary_operator(token->text))	return (cond_unary(parser));
			if (token->type == TOKEN_WORD)									return (cond_binary(parser));

			report(parser, "unexpected token `%s' in conditional command", "unexpected token in conditional command", token, line);
			return (NULL);
		}

	#pragma endregion

	#pragma region "And Or"

		static t_cond *cond_join(t_cond_type type, t_cond *first, t_cond *second) {
			t_cond *cond = cond_new(type, NULL);

			cond->first = first;
			cond->second = second;
			return (cond);
		}

		// a && b && c queda como a && (b && c), igual que en bash, pero se construye en un bucle:
		// con miles de operadores la recursión desbordaría la pila
		static t_cond *cond_chain(t_parser *parser, t_cond_type type, t_token_type operator, t_cond *(*operand)(t_parser *)) {
			t_cond	*first = operand(parser);
			t_cond	**tail = &first;

			if (!first) return (NULL);
			while (parser_peek_type(parser) == operator) {
				parser_skip(parser);

				t_cond *next = operand(parser);
				if (!next) return (cond_free(first), NULL);
				*tail = cond_join(type, *tail, next);
				tail = &(*tail)->second;
			}

			return (first);
		}

		static t_cond *cond_and(t_parser *parser) {
			return (cond_chain(parser, COND_AND, TOKEN_AND_IF, cond_term));
		}

		static t_cond *cond_or(t_parser *parser) {
			return (cond_chain(parser, COND_OR, TOKEN_OR_IF, cond_and));
		}

	#pragma endregion

#pragma endregion

#pragma region "Conditional"

	#pragma region "Error"

		// El error final, como el de bash: fin de entrada, o "syntax error near" con el texto
		// de la línea alrededor de la posición de lectura
		static void *cond_error(t_parser *parser) {
			t_token *token = parser_peek(parser);

			if (token->type == TOKEN_ERROR) return (parser_error(parser));
			if (token->type == TOKEN_EOF) {
				parser_message(parser, "syntax error: unexpected end of file", token->line, 0);
			} else {
				char *near = parser_near_text(parser);
				char *message = lex_alloc(strlen(near) + 32);

				sprintf(message, "syntax error near `%s'", near);
				parser_message(parser, message, token->line, 1);
				free(message);
				free(near);
			}

			return (parser_fail(parser));
		}

	#pragma endregion

	#pragma region "Conditional"

		// [[ expresión ]], sin las redirecciones de detrás
		t_node *parse_conditional(t_parser *parser) {
			t_node *node = node_new(NODE_CONDITIONAL, parser_peek(parser)->line);

			lex_set_conditional(&parser->lexer, 1);
			parser_skip(parser);

			t_cond	*expression = cond_or(parser);
			t_token	*token = parser_peek(parser);

			if (expression && is_cond_end(token)) {
				lex_set_conditional(&parser->lexer, 0);
				parser_skip(parser);
				node->conditional.expression = expression;
				return (node);
			}

			if (expression && token->type != TOKEN_ERROR) {
				report(parser, "syntax error in conditional expression: unexpected token `%s'", "syntax error in conditional expression", token, token->line);
			}
			cond_free(expression);
			node_free(node);
			return (cond_error(parser));
		}

	#pragma endregion

#pragma endregion
