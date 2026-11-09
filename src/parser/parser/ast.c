#pragma region "Includes"

	#include "parser/ast.h"

	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Create"

	t_node *node_new(t_node_type type, int line) {
		t_node *node = lex_alloc(sizeof(t_node));

		memset(node, 0, sizeof(t_node));
		node->type = type;
		node->line = line;

		return (node);
	}

	// La palabra se queda con el texto, los segmentos y los elementos de array del token
	t_word *word_from_token(t_token *token) {
		t_word *word = lex_alloc(sizeof(t_word));

		word->text = token->text;
		word->parts = token->parts;
		word->flags = token->flags;
		word->line = token->line;
		word->array = NULL;
		word->next = NULL;
		token->text = NULL;
		token->parts = NULL;

		t_word **tail = &word->array;
		for (t_token *element = token->elements; element; element = element->next) {
			*tail = word_from_token(element);
			tail = &(*tail)->next;
		}

		return (word);
	}

#pragma endregion

#pragma region "Free"

	#pragma region "Word"

		void word_free(t_word *word) {
			while (word) {
				t_word *next = word->next;
				free(word->text);
				part_free(word->parts);
				word_free(word->array);
				free(word);
				word = next;
			}
		}

	#pragma endregion

	#pragma region "Conditional"

		// Las cadenas de && y || crecen por second: se recorren en bucle, sin recursión
		void cond_free(t_cond *cond) {
			while (cond) {
				t_cond *next = cond->second;

				free(cond->operator);
				word_free(cond->left);
				word_free(cond->right);
				cond_free(cond->first);
				free(cond);
				cond = next;
			}
		}

	#pragma endregion

	#pragma region "Redirection"

		void redir_free(t_redir *redir) {
			while (redir) {
				t_redir *next = redir->next;
				word_free(redir->target);
				free(redir->fd_variable);
				heredoc_free(redir->heredoc);
				free(redir);
				redir = next;
			}
		}

	#pragma endregion

	#pragma region "Items"

		static void list_items_free(t_list_item *item) {
			while (item) {
				t_list_item *next = item->next;
				node_free(item->node);
				free(item);
				item = next;
			}
		}

		static void pipe_items_free(t_pipe_item *item) {
			while (item) {
				t_pipe_item *next = item->next;
				node_free(item->command);
				free(item);
				item = next;
			}
		}

		// a && b && c es un árbol que crece por la izquierda. Se recorre en bucle, porque
		// con miles de operadores la recursión desbordaría la pila
		static void and_or_free(t_node *node) {
			while (node && (node->type == NODE_AND || node->type == NODE_OR)) {
				t_node *left = node->binary.left;

				node_free(node->binary.right);
				redir_free(node->redirs);
				free(node);
				node = left;
			}
			node_free(node);
		}

		static void case_items_free(t_case_item *item) {
			while (item) {
				t_case_item *next = item->next;
				word_free(item->patterns);
				node_free(item->body);
				free(item);
				item = next;
			}
		}

	#pragma endregion

	#pragma region "Node"

		void node_free(t_node *node) {
			if (!node) return;

			switch (node->type) {
				case NODE_LIST:			list_items_free(node->list.items);										break;
				case NODE_AND:
				case NODE_OR:			and_or_free(node);														return;
				case NODE_PIPELINE:		pipe_items_free(node->pipeline.commands);								break;
				case NODE_SIMPLE:		word_free(node->simple.assigns); word_free(node->simple.words);			break;
				case NODE_SUBSHELL:
				case NODE_GROUP:		node_free(node->compound.body);											break;
				case NODE_IF:
					node_free(node->branch.condition);
					node_free(node->branch.then_body);
					node_free(node->branch.else_body);
					break;
				case NODE_WHILE:
				case NODE_UNTIL:		node_free(node->loop.condition); node_free(node->loop.body);			break;
				case NODE_FOR:
				case NODE_SELECT:
					free(node->for_loop.name);
					word_free(node->for_loop.words);
					node_free(node->for_loop.body);
					break;
				case NODE_CASE:			word_free(node->case_command.subject); case_items_free(node->case_command.items);	break;
				case NODE_FUNCTION:		free(node->function.name); node_free(node->function.body);				break;
				case NODE_ARITH:		free(node->arith.expression);											break;
				case NODE_ARITH_FOR:
					free(node->arith_for.init);
					free(node->arith_for.condition);
					free(node->arith_for.step);
					node_free(node->arith_for.body);
					break;
				case NODE_CONDITIONAL:	cond_free(node->conditional.expression);								break;
				case NODE_COPROC:		free(node->coproc.name); node_free(node->coproc.body);					break;
			}

			redir_free(node->redirs);
			free(node);
		}

	#pragma endregion

#pragma endregion

#pragma region "Dump"

	// Volcado de depuración, con SH42_DEBUG_AST. Una línea por elemento, sangrada según la profundidad

	static void dump_node(const t_node *node, int depth);

	#pragma region "Helpers"

		static const char *text_or_empty(const char *text) {
			if (!text) return ("");
			return (text);
		}

		static void dump_indent(int depth) {
			for (int i = 0; i < depth; ++i) fputs("  ", stdout);
		}

		static void dump_line(int depth, const char *label, const char *text) {
			dump_indent(depth);
			fputs(label, stdout);
			if (text) {
				fputc(' ', stdout);
				dump_escaped(text, strlen(text), stdout);
			}
			fputc('\n', stdout);
		}

		// Los elementos de un array van debajo de su palabra
		static void dump_words(int depth, const char *label, const t_word *word) {
			for (; word; word = word->next) {
				dump_line(depth, label, word->text);
				dump_words(depth + 1, "element", word->array);
			}
		}

		static void dump_cond(int depth, const t_cond *cond) {
			static const char *names[] = {
				[COND_AND] = "and",	[COND_OR] = "or",	[COND_NOT] = "not",	[COND_UNARY] = "unary",	[COND_BINARY] = "binary",
			};

			dump_indent(depth);
			fputs(names[cond->type], stdout);
			if (cond->operator) printf(" %s", cond->operator);
			fputc('\n', stdout);

			if (cond->left)		dump_words(depth + 1, "word", cond->left);
			if (cond->right)	dump_words(depth + 1, "word", cond->right);
			if (cond->first)	dump_cond(depth + 1, cond->first);
			if (cond->second)	dump_cond(depth + 1, cond->second);
		}

		static void dump_child(int depth, const char *label, const t_node *node) {
			if (!node) return;

			dump_line(depth, label, NULL);
			dump_node(node, depth + 1);
		}

	#pragma endregion

	#pragma region "Redirections"

		static const char *redir_operator(const t_redir *redir) {
			static const char *operators[] = {
				[REDIR_IN] = "<",				[REDIR_OUT] = ">",				[REDIR_APPEND] = ">>",
				[REDIR_CLOBBER] = ">|",			[REDIR_IN_OUT] = "<>",			[REDIR_HEREDOC] = "<<",
				[REDIR_HERESTRING] = "<<<",		[REDIR_DUP_IN] = "<&",			[REDIR_DUP_OUT] = ">&",
				[REDIR_OUT_ALL] = "&>",			[REDIR_APPEND_ALL] = "&>>",
			};

			if (redir->type == REDIR_HEREDOC && redir->heredoc && redir->heredoc->strip_tabs) return ("<<-");
			return (operators[redir->type]);
		}

		static void dump_redirs(int depth, const t_redir *redir) {
			for (; redir; redir = redir->next) {
				dump_indent(depth);
				printf("redir %s", redir_operator(redir));
				if (redir->fd >= 0)		printf(" fd=%d", redir->fd);
				if (redir->fd_variable)	printf(" var=%s", redir->fd_variable);
				if (redir->target) {
					fputc(' ', stdout);
					dump_escaped(redir->target->text, strlen(redir->target->text), stdout);
				}
				if (redir->type == REDIR_DUP_IN || redir->type == REDIR_DUP_OUT) {
					if (redir->dup_kind == DUP_FD)		printf(" (fd %d)", redir->dup_fd);
					if (redir->dup_kind == DUP_MOVE)	printf(" (move %d)", redir->dup_fd);
					if (redir->dup_kind == DUP_CLOSE)	printf(" (close)");
					if (redir->dup_kind == DUP_WORD)	printf(" (word)");
				}
				if (redir->heredoc) {
					printf((redir->heredoc->expand) ? " (expand) " : " (literal) ");
					dump_escaped(redir->heredoc->body, strlen(redir->heredoc->body), stdout);
				}
				fputc('\n', stdout);
			}
		}

	#pragma endregion

	#pragma region "Node"

		static void dump_node(const t_node *node, int depth) {
			static const char *names[] = {
				[NODE_LIST] = "list",			[NODE_AND] = "and",				[NODE_OR] = "or",
				[NODE_PIPELINE] = "pipeline",	[NODE_SIMPLE] = "simple",		[NODE_SUBSHELL] = "subshell",
				[NODE_GROUP] = "group",			[NODE_IF] = "if",				[NODE_WHILE] = "while",
				[NODE_UNTIL] = "until",			[NODE_FOR] = "for",				[NODE_SELECT] = "select",
				[NODE_CASE] = "case",			[NODE_FUNCTION] = "function",	[NODE_ARITH] = "arith",
				[NODE_ARITH_FOR] = "arith_for",	[NODE_CONDITIONAL] = "conditional",	[NODE_COPROC] = "coproc",
			};

			dump_indent(depth);
			fputs(names[node->type], stdout);

			switch (node->type) {
				case NODE_LIST:
					fputc('\n', stdout);
					for (const t_list_item *item = node->list.items; item; item = item->next) {
						dump_child(depth + 1, (item->background) ? "item &" : "item", item->node);
					}
					break;
				case NODE_AND:
				case NODE_OR:
					fputc('\n', stdout);
					dump_node(node->binary.left, depth + 1);
					dump_node(node->binary.right, depth + 1);
					break;
				case NODE_PIPELINE:
					if (node->pipeline.timed)	fputs((node->pipeline.posix) ? " time -p" : " time", stdout);
					if (node->pipeline.negate)	fputs(" !", stdout);
					fputc('\n', stdout);
					for (const t_pipe_item *item = node->pipeline.commands; item; item = item->next) {
						if (item->command) dump_child(depth + 1, (item->pipe_stderr) ? "command |&" : "command", item->command);
					}
					break;
				case NODE_SIMPLE:
					fputc('\n', stdout);
					dump_words(depth + 1, "assign", node->simple.assigns);
					dump_words(depth + 1, "word", node->simple.words);
					break;
				case NODE_SUBSHELL:
				case NODE_GROUP:
					fputc('\n', stdout);
					dump_node(node->compound.body, depth + 1);
					break;
				case NODE_IF:
					fputc('\n', stdout);
					dump_child(depth + 1, "condition", node->branch.condition);
					dump_child(depth + 1, "then", node->branch.then_body);
					dump_child(depth + 1, "else", node->branch.else_body);
					break;
				case NODE_WHILE:
				case NODE_UNTIL:
					fputc('\n', stdout);
					dump_child(depth + 1, "condition", node->loop.condition);
					dump_child(depth + 1, "body", node->loop.body);
					break;
				case NODE_FOR:
				case NODE_SELECT:
					printf(" %s%s\n", node->for_loop.name, (node->for_loop.has_in) ? " in" : "");
					dump_words(depth + 1, "word", node->for_loop.words);
					dump_child(depth + 1, "body", node->for_loop.body);
					break;
				case NODE_CASE:
					printf(" %s\n", node->case_command.subject->text);
					for (const t_case_item *item = node->case_command.items; item; item = item->next) {
						dump_indent(depth + 1);
						fputs("pattern", stdout);
						for (const t_word *pattern = item->patterns; pattern; pattern = pattern->next) printf(" %s", pattern->text);
						printf(" %s\n", token_type_name(item->terminator));
						if (item->body) dump_node(item->body, depth + 2);
					}
					break;
				case NODE_FUNCTION:
					printf(" %s\n", node->function.name);
					dump_node(node->function.body, depth + 1);
					break;
				case NODE_ARITH:
					printf(" %s\n", node->arith.expression);
					break;
				case NODE_ARITH_FOR:
					printf(" %s; %s; %s\n", text_or_empty(node->arith_for.init), text_or_empty(node->arith_for.condition), text_or_empty(node->arith_for.step));
					dump_child(depth + 1, "body", node->arith_for.body);
					break;
				case NODE_CONDITIONAL:
					fputc('\n', stdout);
					dump_cond(depth + 1, node->conditional.expression);
					break;
				case NODE_COPROC:
					if (node->coproc.name) printf(" %s", node->coproc.name);
					fputc('\n', stdout);
					dump_node(node->coproc.body, depth + 1);
					break;
			}

			dump_redirs(depth + 1, node->redirs);
		}

		void node_dump(const t_node *node) {
			if (node) dump_node(node, 0);
			fflush(stdout);
		}

	#pragma endregion

#pragma endregion
