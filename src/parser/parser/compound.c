#pragma region "Includes"

	#include "parser/parser.h"

	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Helpers"

	#pragma region "Finish"

		// Las redirecciones que siguen a un compuesto son suyas
		static t_node *compound_finish(t_parser *parser, t_node *node) {
			if (parse_redirections(parser, &node->redirs)) return (node_free(node), NULL);
			return (node);
		}

	#pragma endregion

	#pragma region "Expect"

		// Consume el token esperado. Si es otro, informa del error y devuelve 0
		static int expect(t_parser *parser, t_token_type type) {
			if (parser_peek_type(parser) != type) return (parser_error(parser), 0);

			parser_skip(parser);
			return (1);
		}

	#pragma endregion

	#pragma region "In"

		// in de for y case. Tras un salto de línea el lexer lo da como palabra, porque ya no es
		// la tercera del comando, pero bash lo sigue aceptando: for i<salto>in a b
		static int at_in(t_parser *parser) {
			const t_token *token = parser_peek(parser);

			if (token->type == TOKEN_IN) return (1);
			return (token->type == TOKEN_WORD && !(token->flags & TOKEN_FLAG_QUOTED) && !strcmp(token->text, "in"));
		}

	#pragma endregion

	#pragma region "Take Word"

		static t_word *take_word(t_parser *parser) {
			t_token	*token = parser_take(parser);
			t_word	*word = word_from_token(token);

			token_free(token);
			return (word);
		}

	#pragma endregion

#pragma endregion

#pragma region "Subshell And Group"

	// ( lista ) y { lista; }, sin las redirecciones de detrás. Con opened, la apertura ya se ha consumido
	t_node *parse_grouping(t_parser *parser, t_node_type type, t_token_type close, int opened) {
		t_node *node = node_new(type, parser_peek(parser)->line);
		if (!opened) parser_skip(parser);

		node->compound.body = parse_compound_list(parser);
		if (!node->compound.body) return (node_free(node), NULL);
		if (!expect(parser, close)) return (node_free(node), NULL);

		return (node);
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

		return (node);
	}

#pragma endregion

#pragma region "If"

	#pragma region "Clause"

		// if y sus elif, con su condición, then y su cuerpo. Un elif es otro if en la rama else,
		// que comparte el fi del primero. Se leen en un bucle, porque con miles de elif la
		// recursión desbordaría la pila
		static t_node *parse_if_clause(t_parser *parser) {
			t_node	*first = NULL;
			t_node	**tail = &first;

			do {
				t_node *node = node_new(NODE_IF, parser_peek(parser)->line);
				*tail = node;
				parser_skip(parser);

				node->branch.condition = parse_compound_list(parser);
				if (!node->branch.condition)		return (node_free(first), NULL);
				if (!expect(parser, TOKEN_THEN))	return (node_free(first), NULL);

				node->branch.then_body = parse_compound_list(parser);
				if (!node->branch.then_body) return (node_free(first), NULL);
				tail = &node->branch.else_body;
			} while (parser_peek_type(parser) == TOKEN_ELIF);

			if (parser_peek_type(parser) == TOKEN_ELSE) {
				parser_skip(parser);
				*tail = parse_compound_list(parser);
				if (!*tail) return (node_free(first), NULL);
			}

			return (first);
		}

	#pragma endregion

	#pragma region "If"

		static t_node *parse_if(t_parser *parser) {
			t_node *node = parse_if_clause(parser);
			if (!node) return (NULL);
			if (!expect(parser, TOKEN_FI)) return (node_free(node), NULL);

			return (node);
		}

	#pragma endregion

#pragma endregion

#pragma region "Loops"

	#pragma region "Do Group"

		// do lista done
		static t_node *parse_do_group(t_parser *parser) {
			if (!expect(parser, TOKEN_DO)) return (NULL);

			t_node *body = parse_compound_list(parser);
			if (!body) return (NULL);
			if (!expect(parser, TOKEN_DONE)) return (node_free(body), NULL);

			return (body);
		}

	#pragma endregion

	#pragma region "While And Until"

		static t_node *parse_loop(t_parser *parser, t_node_type type) {
			t_node *node = node_new(type, parser_peek(parser)->line);
			parser_skip(parser);

			node->loop.condition = parse_compound_list(parser);
			if (!node->loop.condition) return (node_free(node), NULL);

			node->loop.body = parse_do_group(parser);
			if (!node->loop.body) return (node_free(node), NULL);

			return (node);
		}

	#pragma endregion

	#pragma region "For Words"

		// in palabras, terminadas en ; o salto de línea. La lista puede estar vacía
		static int parse_for_words(t_parser *parser, t_node *node) {
			t_word **tail = &node->for_loop.words;

			node->for_loop.has_in = 1;
			parser_skip(parser);
			while (parser_peek_type(parser) == TOKEN_WORD) {
				*tail = take_word(parser);
				tail = &(*tail)->next;
			}

			t_token_type type = parser_peek_type(parser);
			if (type != TOKEN_SEMI && type != TOKEN_NEWLINE) return (parser_error(parser), 0);
			parser_skip(parser);

			return (1);
		}

	#pragma endregion

	#pragma region "Arithmetic For"

		#pragma region "Split"

			// Fin de una de las tres expresiones: el siguiente ; fuera de comillas y paréntesis
			static size_t expression_end(const char *text, size_t i) {
				int		depth = 0;
				char	quote = 0;

				for (; text[i]; ++i) {
					if (quote) {
						if (text[i] == '\\' && quote == '"' && text[i + 1])	i++;
						else if (text[i] == quote)							quote = 0;
						continue;
					}
					if (text[i] == '\\' && text[i + 1])	i++;
					else if (text[i] == '\'' || text[i] == '"')	quote = text[i];
					else if (text[i] == '(')			depth++;
					else if (text[i] == ')' && depth)	depth--;
					else if (text[i] == ';' && !depth)	break;
				}

				return (i);
			}

			// Parte la expresión en inicio, condición y paso, como make_arith_for_command de bash.
			// Una vacía queda a NULL. Devuelve 0 si no son tres
			static int split_arith_for(t_parser *parser, t_node *node, const char *text, int line) {
				char	**parts[3] = { &node->arith_for.init, &node->arith_for.condition, &node->arith_for.step };
				int		count = 0;
				size_t	i = 0;

				while (count < 4) {
					while (text[i] == ' ' || text[i] == '\t' || text[i] == '\n') i++;
					size_t start = i;
					i = expression_end(text, start);

					if (count < 3 && i > start) {
						*parts[count] = lex_alloc(i - start + 1);
						memcpy(*parts[count], text + start, i - start);
						(*parts[count])[i - start] = '\0';
					}
					count++;

					if (!text[i]) break;
					i++;
				}

				if (count == 3) return (1);
				if (count < 3)	parser_message(parser, "syntax error: arithmetic expression required", line, 0);
				else			parser_message(parser, "syntax error: `;' unexpected", line, 0);

				char *message = lex_alloc(strlen(text) + 32);
				sprintf(message, "syntax error: `((%s))'", text);
				parser_message(parser, message, line, 0);
				free(message);
				return (0);
			}

		#pragma endregion

		#pragma region "Arithmetic For"

			// for (( inicio; condición; paso )) [;] do lista; done, o con { lista; }. Como bash,
			// las tres expresiones se comprueban después de leer el cuerpo
			static t_node *parse_arith_for(t_parser *parser, int line) {
				t_node	*node = node_new(NODE_ARITH_FOR, line);
				t_token	*token = parser_take(parser);
				char	*expression = token->parts->value;
				int		expression_line = token->line;

				token->parts->value = NULL;
				token_free(token);

				if (parser_peek_type(parser) == TOKEN_SEMI) parser_skip(parser);
				parser_skip_newlines(parser);

				if (parser_peek_type(parser) == TOKEN_LBRACE)	node->arith_for.body = parse_grouping(parser, NODE_GROUP, TOKEN_RBRACE, 0);
				else											node->arith_for.body = parse_do_group(parser);

				if (!node->arith_for.body || !split_arith_for(parser, node, expression, expression_line)) {
					free(expression);
					node_free(node);
					if (parser->error) return (NULL);
					return (parser_fail(parser));
				}

				free(expression);
				return (node);
			}

		#pragma endregion

	#pragma endregion

	#pragma region "For And Select"

		// for nombre [in palabras]; do lista; done. Sin in, el ; es opcional, y bash acepta
		// también un grupo { lista; } en lugar de do y done. select tiene la misma forma
		static t_node *parse_for(t_parser *parser, t_node_type type) {
			int line = parser_peek(parser)->line;
			parser_skip(parser);
			if (type == NODE_FOR && parser_peek_type(parser) == TOKEN_ARITH_COMMAND) return (parse_arith_for(parser, line));

			t_node *node = node_new(type, line);

			if (parser_peek_type(parser) != TOKEN_WORD) return (node_free(node), parser_error(parser));
			t_token *name = parser_take(parser);
			node->for_loop.name = name->text;
			name->text = NULL;
			token_free(name);

			parser_skip_newlines(parser);
			if (at_in(parser)) {
				if (!parse_for_words(parser, node)) return (node_free(node), NULL);
			} else if (parser_peek_type(parser) == TOKEN_SEMI) {
				parser_skip(parser);
			}
			parser_skip_newlines(parser);

			if (parser_peek_type(parser) == TOKEN_LBRACE)	node->for_loop.body = parse_grouping(parser, NODE_GROUP, TOKEN_RBRACE, 0);
			else											node->for_loop.body = parse_do_group(parser);
			if (!node->for_loop.body) return (node_free(node), NULL);

			return (node);
		}

	#pragma endregion

#pragma endregion

#pragma region "Case"

	#pragma region "Is Terminator"

		static int is_case_terminator(t_token_type type) {
			return (type == TOKEN_DSEMI || type == TOKEN_SEMI_AMP || type == TOKEN_DSEMI_AMP);
		}

	#pragma endregion

	#pragma region "Item"

		// [(] patrón [| patrón]... ) [lista] [;; | ;& | ;;&]. Sin terminador, tiene que seguir esac
		static int parse_case_item(t_parser *parser, t_case_item *item) {
			t_word **tail = &item->patterns;

			if (parser_peek_type(parser) == TOKEN_LPAREN) parser_skip(parser);
			while (1) {
				if (parser_peek_type(parser) != TOKEN_WORD) return (parser_error(parser), 0);
				*tail = take_word(parser);
				tail = &(*tail)->next;

				if (parser_peek_type(parser) != TOKEN_PIPE) break;
				parser_skip(parser);
			}
			if (!expect(parser, TOKEN_RPAREN)) return (0);

			parser_skip_newlines(parser);
			if (starts_command(parser_peek_type(parser))) {
				item->body = parse_compound_list(parser);
				if (!item->body) return (0);
			}

			t_token_type type = parser_peek_type(parser);
			if (type == TOKEN_ESAC) {
				item->terminator = TOKEN_ESAC;
				return (1);
			}
			if (!is_case_terminator(type)) return (parser_error(parser), 0);

			item->terminator = type;
			parser_skip(parser);
			return (1);
		}

	#pragma endregion

	#pragma region "Subject"

		// case palabra [saltos de línea] in. Si in llega como palabra, el lexer aún no sabe
		// que lo que sigue son patrones
		static int parse_case_subject(t_parser *parser, t_node *node) {
			if (parser_peek_type(parser) != TOKEN_WORD) return (parser_error(parser), 0);
			node->case_command.subject = take_word(parser);

			parser_skip_newlines(parser);
			if (!at_in(parser)) return (parser_error(parser), 0);
			if (parser_peek_type(parser) == TOKEN_WORD) parser->lexer.case_pattern = 1;
			parser_skip(parser);

			return (1);
		}

	#pragma endregion

	#pragma region "Case"

		static t_node *parse_case(t_parser *parser) {
			t_node *node = node_new(NODE_CASE, parser_peek(parser)->line);
			parser_skip(parser);

			if (!parse_case_subject(parser, node)) return (node_free(node), NULL);

			t_case_item **tail = &node->case_command.items;
			while (1) {
				parser_skip_newlines(parser);
				if (parser_peek_type(parser) == TOKEN_ESAC) break;

				// El elemento se enlaza antes de leerlo para que node_free lo libere si hay un error
				t_case_item *item = lex_alloc(sizeof(t_case_item));
				memset(item, 0, sizeof(t_case_item));
				*tail = item;
				tail = &item->next;

				if (!parse_case_item(parser, item)) return (node_free(node), NULL);
				if (item->terminator == TOKEN_ESAC) break;
			}
			parser_skip(parser);

			return (node);
		}

	#pragma endregion

#pragma endregion

#pragma region "Compound Command"

	#pragma region "Starts Compound"

		int starts_compound(t_token_type type) {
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

	#pragma region "Body"

		static t_node *parse_compound_body(t_parser *parser) {
			switch (parser_peek_type(parser)) {
				case TOKEN_LPAREN:			return (parse_grouping(parser, NODE_SUBSHELL, TOKEN_RPAREN, 0));
				case TOKEN_LBRACE:			return (parse_grouping(parser, NODE_GROUP, TOKEN_RBRACE, 0));
				case TOKEN_ARITH_COMMAND:	return (parse_arith_command(parser));
				case TOKEN_IF:				return (parse_if(parser));
				case TOKEN_WHILE:			return (parse_loop(parser, NODE_WHILE));
				case TOKEN_UNTIL:			return (parse_loop(parser, NODE_UNTIL));
				case TOKEN_FOR:				return (parse_for(parser, NODE_FOR));
				case TOKEN_SELECT:			return (parse_for(parser, NODE_SELECT));
				case TOKEN_CASE:			return (parse_case(parser));
				case TOKEN_DLBRACKET:		return (parse_conditional(parser));
				default:					return (parser_error(parser));
			}
		}

	#pragma endregion

	#pragma region "Compound Command"

		// Un compuesto seguido de sus redirecciones
		// Un compuesto dentro de otro suma un nivel. Pasado el tope, bash también da el error en
		// el token que abre el compuesto, aunque por llenar la pila de su gramática
		t_node *parse_compound_command(t_parser *parser) {
			if (lex_too_deep(&parser->lexer)) return (parser_error(parser));

			parser->lexer.depth++;
			t_node *node = parse_compound_body(parser);
			parser->lexer.depth--;
			if (!node) return (NULL);

			return (compound_finish(parser, node));
		}

	#pragma endregion

#pragma endregion
