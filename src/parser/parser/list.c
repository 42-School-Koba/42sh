#pragma region "Includes"

	#include "parser/parser.h"

	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Starts Command"

	// Tokens con los que puede empezar un comando. Cualquier otro cierra la lista en curso
	int starts_command(t_token_type type) {
		switch (type) {
			case TOKEN_WORD: case TOKEN_IO_NUMBER: case TOKEN_IO_VARNAME: case TOKEN_ARITH_COMMAND:
			case TOKEN_LESS: case TOKEN_GREAT: case TOKEN_DGREAT: case TOKEN_CLOBBER: case TOKEN_LESSGREAT:
			case TOKEN_DLESS: case TOKEN_DLESSDASH: case TOKEN_TLESS: case TOKEN_LESSAND: case TOKEN_GREATAND:
			case TOKEN_AND_GREAT: case TOKEN_AND_DGREAT:
			case TOKEN_LPAREN: case TOKEN_LBRACE: case TOKEN_BANG: case TOKEN_TIME:
			case TOKEN_IF: case TOKEN_WHILE: case TOKEN_UNTIL: case TOKEN_FOR: case TOKEN_SELECT:
			case TOKEN_CASE: case TOKEN_FUNCTION: case TOKEN_COPROC: case TOKEN_DLBRACKET:
				return (1);
			default:
				return (0);
		}
	}

#pragma endregion

#pragma region "List"

	#pragma region "Builder"

		// Añade un elemento a la lista. Una lista de un solo elemento sin & se queda en el elemento
		static void list_append(t_node *list, t_list_item **tail, t_node *node) {
			t_list_item *item = lex_alloc(sizeof(t_list_item));

			item->node = node;
			item->background = 0;
			item->next = NULL;
			if (*tail)	(*tail)->next = item;
			else		list->list.items = item;
			*tail = item;
		}

		static t_node *list_finish(t_node *list) {
			t_list_item *item = list->list.items;
			if (!item || item->next || item->background) return (list);

			t_node *node = item->node;
			free(item);
			free(list);
			return (node);
		}

	#pragma endregion

	#pragma region "List"

		// Lista de una orden completa: and_or separados por ; o &, hasta el salto de línea.
		// Puede acabar en ; o &
		t_node *parse_list(t_parser *parser) {
			t_node		*list = node_new(NODE_LIST, parser_peek(parser)->line);
			t_list_item	*tail = NULL;

			while (1) {
				t_node *node = parse_and_or(parser);
				if (!node) return (node_free(list), NULL);
				list_append(list, &tail, node);

				t_token_type type = parser_peek_type(parser);
				if (type != TOKEN_SEMI && type != TOKEN_AMP) break;

				tail->background = (type == TOKEN_AMP);
				parser_skip(parser);
				type = parser_peek_type(parser);
				if (type == TOKEN_NEWLINE || type == TOKEN_EOF) break;
			}

			return (list_finish(list));
		}

	#pragma endregion

	#pragma region "Compound List"

		// Cuerpo de un compuesto: los saltos de línea separan como ;, y la lista termina en el
		// primer token que no puede empezar un comando, como ), } o fi
		t_node *parse_compound_list(t_parser *parser) {
			parser_skip_newlines(parser);

			t_node		*list = node_new(NODE_LIST, parser_peek(parser)->line);
			t_list_item	*tail = NULL;

			while (1) {
				if (!starts_command(parser_peek_type(parser))) return (node_free(list), parser_error(parser));

				t_node *node = parse_and_or(parser);
				if (!node) return (node_free(list), NULL);
				list_append(list, &tail, node);

				t_token_type type = parser_peek_type(parser);
				if (type != TOKEN_SEMI && type != TOKEN_AMP && type != TOKEN_NEWLINE) break;

				tail->background = (type == TOKEN_AMP);
				parser_skip(parser);
				parser_skip_newlines(parser);
				if (!starts_command(parser_peek_type(parser))) break;
			}

			return (list_finish(list));
		}

	#pragma endregion

#pragma endregion

#pragma region "And Or"

	// Pipelines unidos por && y ||, de izquierda a derecha. Detrás del operador puede haber saltos de línea
	t_node *parse_and_or(t_parser *parser) {
		t_node *left = parse_pipeline(parser);
		if (!left) return (NULL);

		while (1) {
			t_token_type type = parser_peek_type(parser);
			if (type != TOKEN_AND_IF && type != TOKEN_OR_IF) return (left);

			t_node *node = node_new(NODE_AND, parser_peek(parser)->line);
			if (type == TOKEN_OR_IF) node->type = NODE_OR;
			parser_skip(parser);
			parser_skip_newlines(parser);

			node->binary.left = left;
			node->binary.right = parse_pipeline(parser);
			if (!node->binary.right) return (node_free(node), NULL);
			left = node;
		}
	}

#pragma endregion

#pragma region "Pipeline"

	#pragma region "Prefix"

		// time [-p] [--] y !, en cualquier orden y repetidos. Dos ! se anulan, como en bash
		static void parse_pipeline_prefix(t_parser *parser, t_node *pipeline) {
			while (1) {
				t_token_type type = parser_peek_type(parser);

				if (type == TOKEN_BANG) {
					pipeline->pipeline.negate = !pipeline->pipeline.negate;
					parser_skip(parser);
				} else if (type == TOKEN_TIME) {
					pipeline->pipeline.timed = 1;
					parser_skip(parser);
					const t_token *option = parser_peek(parser);
					if (option->type == TOKEN_WORD && !strcmp(option->text, "-p")) {
						pipeline->pipeline.posix = 1;
						parser_skip(parser);
						option = parser_peek(parser);
					}
					// Como en bash, time -- también usa el formato de POSIX
					if (option->type == TOKEN_WORD && !strcmp(option->text, "--")) {
						pipeline->pipeline.posix = 1;
						parser_skip(parser);
					}
				} else {
					return;
				}
			}
		}

	#pragma endregion

	#pragma region "Ends Pipeline"

		// ! y time solos son válidos: forman un pipeline vacío
		static int ends_pipeline(t_token_type type) {
			return (type == TOKEN_NEWLINE || type == TOKEN_EOF || type == TOKEN_SEMI || type == TOKEN_AMP
				|| type == TOKEN_AND_IF || type == TOKEN_OR_IF);
		}

	#pragma endregion

	#pragma region "Append"

		static t_pipe_item *pipe_append(t_node *pipeline, t_pipe_item *tail, t_node *command) {
			t_pipe_item *item = lex_alloc(sizeof(t_pipe_item));

			item->command = command;
			item->pipe_stderr = 0;
			item->next = NULL;
			if (tail)	tail->next = item;
			else		pipeline->pipeline.commands = item;

			return (item);
		}

	#pragma endregion

	#pragma region "Pipeline"

		// Comandos unidos por | y |&. Un comando solo, sin ! ni time, no lleva nodo de pipeline
		t_node *parse_pipeline(t_parser *parser) {
			t_node *pipeline = node_new(NODE_PIPELINE, parser_peek(parser)->line);
			parse_pipeline_prefix(parser, pipeline);

			int prefixed = (pipeline->pipeline.negate || pipeline->pipeline.timed);
			if (prefixed && ends_pipeline(parser_peek_type(parser))) return (pipeline);
			if (!starts_command(parser_peek_type(parser))) return (node_free(pipeline), parser_error(parser));

			t_node *command = parse_command(parser);
			if (!command) return (node_free(pipeline), NULL);

			t_token_type type = parser_peek_type(parser);
			if (!prefixed && type != TOKEN_PIPE && type != TOKEN_PIPE_AMP) {
				free(pipeline);
				return (command);
			}

			t_pipe_item *tail = pipe_append(pipeline, NULL, command);
			while (type == TOKEN_PIPE || type == TOKEN_PIPE_AMP) {
				tail->pipe_stderr = (type == TOKEN_PIPE_AMP);
				parser_skip(parser);
				parser_skip_newlines(parser);
				if (!starts_command(parser_peek_type(parser))) return (node_free(pipeline), parser_error(parser));

				command = parse_command(parser);
				if (!command) return (node_free(pipeline), NULL);
				tail = pipe_append(pipeline, tail, command);
				type = parser_peek_type(parser);
			}

			return (pipeline);
		}

	#pragma endregion

#pragma endregion
