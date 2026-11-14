#pragma region "Includes"

	#include "parser/ast.h"

	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "And Or Spine"

	static int is_inner_and_or(const t_node *node) {
		return (node && (node->type == NODE_AND || node->type == NODE_OR) && !node->redirs);
	}

	// Los nodos && y || de a && b || c ..., de arriba abajo: el primero es node y el último el
	// que tiene a la izquierda el primer pipeline. Bajan por la izquierda mientras no lleven
	// redirecciones. Quien ejecuta o escribe la orden los recorre en bucle, porque con miles de
	// operadores la recursión desbordaría la pila. Si caben, van en local; si no, en un array
	// nuevo que libera quien llama. NULL si no hay memoria
	const t_node **and_or_spine(const t_node *node, const t_node **local, size_t local_size, size_t *count) {
		size_t total = 1;
		for (const t_node *current = node->binary.left; is_inner_and_or(current); current = current->binary.left) total++;

		const t_node **spine = local;
		if (total > local_size) spine = malloc(total * sizeof(*spine));
		if (!spine) return (NULL);

		spine[0] = node;
		for (size_t i = 1; i < total; ++i) spine[i] = spine[i - 1]->binary.left;
		*count = total;
		return (spine);
	}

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

		// Los elif son ifs en la rama else, uno dentro de otro: en bucle, como && y ||
		static void if_free(t_node *node) {
			while (node && node->type == NODE_IF) {
				t_node *next = node->branch.else_body;

				node_free(node->branch.condition);
				node_free(node->branch.then_body);
				redir_free(node->redirs);
				free(node);
				node = next;
			}
			node_free(node);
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
				case NODE_IF:			if_free(node);															return;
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

#pragma region "Clone"

	// Copia profunda de un nodo, para las funciones: la definición se queda con su copia y el
	// AST de la orden se puede liberar. Las cadenas largas (listas, && y ||) se recorren en bucle

	#pragma region "Strings"

		static char *string_clone(const char *value) {
			if (!value) return (NULL);
			return (lex_strdup(value));
		}

	#pragma endregion

	#pragma region "Word"

		static t_part *part_clone(const t_part *part) {
			t_part	*head = NULL;
			t_part	**tail = &head;

			for (; part; part = part->next) {
				t_part *copy = lex_alloc(sizeof(t_part));

				*copy = *part;
				copy->value = lex_alloc(part->len + 1);
				if (part->len) memcpy(copy->value, part->value, part->len);
				copy->value[part->len] = '\0';
				if (copy->bodies) copy->bodies->refs++;
				copy->next = NULL;
				*tail = copy;
				tail = &copy->next;
			}
			return (head);
		}

		static t_word *word_clone(const t_word *word) {
			t_word	*head = NULL;
			t_word	**tail = &head;

			for (; word; word = word->next) {
				t_word *copy = lex_alloc(sizeof(t_word));

				*copy = *word;
				copy->text = string_clone(word->text);
				copy->parts = part_clone(word->parts);
				copy->array = word_clone(word->array);
				copy->next = NULL;
				*tail = copy;
				tail = &copy->next;
			}
			return (head);
		}

	#pragma endregion

	#pragma region "Conditional"

		// Las cadenas de && y || de [[ ]] crecen por second, como en cond_free
		static t_cond *cond_clone(const t_cond *cond) {
			t_cond	*head = NULL;
			t_cond	**tail = &head;

			for (; cond; cond = cond->second) {
				t_cond *copy = lex_alloc(sizeof(t_cond));

				*copy = *cond;
				copy->operator = string_clone(cond->operator);
				copy->left = word_clone(cond->left);
				copy->right = word_clone(cond->right);
				copy->first = cond_clone(cond->first);
				copy->second = NULL;
				*tail = copy;
				tail = &copy->second;
			}
			return (head);
		}

	#pragma endregion

	#pragma region "Redirection"

		static t_heredoc *heredoc_clone(const t_heredoc *heredoc) {
			if (!heredoc) return (NULL);

			t_heredoc *copy = lex_alloc(sizeof(t_heredoc));
			*copy = *heredoc;
			copy->delimiter = string_clone(heredoc->delimiter);
			copy->body = string_clone(heredoc->body);
			return (copy);
		}

		static t_redir *redir_clone(const t_redir *redir) {
			t_redir	*head = NULL;
			t_redir	**tail = &head;

			for (; redir; redir = redir->next) {
				t_redir *copy = lex_alloc(sizeof(t_redir));

				*copy = *redir;
				copy->fd_variable = string_clone(redir->fd_variable);
				copy->target = word_clone(redir->target);
				copy->heredoc = heredoc_clone(redir->heredoc);
				copy->next = NULL;
				*tail = copy;
				tail = &copy->next;
			}
			return (head);
		}

	#pragma endregion

	#pragma region "Items"

		static t_list_item *list_items_clone(const t_list_item *item) {
			t_list_item	*head = NULL;
			t_list_item	**tail = &head;

			for (; item; item = item->next) {
				t_list_item *copy = lex_alloc(sizeof(t_list_item));

				copy->node = node_clone(item->node);
				copy->background = item->background;
				copy->next = NULL;
				*tail = copy;
				tail = &copy->next;
			}
			return (head);
		}

		static t_pipe_item *pipe_items_clone(const t_pipe_item *item) {
			t_pipe_item	*head = NULL;
			t_pipe_item	**tail = &head;

			for (; item; item = item->next) {
				t_pipe_item *copy = lex_alloc(sizeof(t_pipe_item));

				copy->command = node_clone(item->command);
				copy->pipe_stderr = item->pipe_stderr;
				copy->next = NULL;
				*tail = copy;
				tail = &copy->next;
			}
			return (head);
		}

		static t_case_item *case_items_clone(const t_case_item *item) {
			t_case_item	*head = NULL;
			t_case_item	**tail = &head;

			for (; item; item = item->next) {
				t_case_item *copy = lex_alloc(sizeof(t_case_item));

				copy->patterns = word_clone(item->patterns);
				copy->body = node_clone(item->body);
				copy->terminator = item->terminator;
				copy->next = NULL;
				*tail = copy;
				tail = &copy->next;
			}
			return (head);
		}

		// a && b && c crece por la izquierda: se copia desde el fondo de la espina, en bucle
		static t_node *and_or_clone(const t_node *node) {
			size_t			count = 0;
			const t_node	*leftmost = node;

			while (leftmost->type == NODE_AND || leftmost->type == NODE_OR) {
				leftmost = leftmost->binary.left;
				count++;
			}

			const t_node **spine = lex_alloc(count * sizeof(t_node *));
			const t_node *current = node;
			for (size_t i = 0; i < count; ++i) {
				spine[i] = current;
				current = current->binary.left;
			}

			t_node *result = node_clone(leftmost);
			for (size_t i = count; i > 0; --i) {
				const t_node	*original = spine[i - 1];
				t_node			*copy = node_new(original->type, original->line);

				copy->binary.left = result;
				copy->binary.right = node_clone(original->binary.right);
				copy->redirs = redir_clone(original->redirs);
				result = copy;
			}
			free(spine);
			return (result);
		}

		// Los elif, en bucle por la rama else
		static t_node *if_clone(const t_node *node) {
			t_node	*result = NULL;
			t_node	**tail = &result;

			for (; node && node->type == NODE_IF; node = node->branch.else_body) {
				t_node *copy = node_new(NODE_IF, node->line);

				*copy = *node;
				copy->redirs = redir_clone(node->redirs);
				copy->branch.condition = node_clone(node->branch.condition);
				copy->branch.then_body = node_clone(node->branch.then_body);
				copy->branch.else_body = NULL;
				*tail = copy;
				tail = &copy->branch.else_body;
			}
			*tail = node_clone(node);
			return (result);
		}

	#pragma endregion

	#pragma region "Node"

		t_node *node_clone(const t_node *node) {
			if (!node) return (NULL);
			if (node->type == NODE_AND || node->type == NODE_OR) return (and_or_clone(node));
			if (node->type == NODE_IF) return (if_clone(node));

			t_node *copy = node_new(node->type, node->line);
			*copy = *node;
			copy->redirs = redir_clone(node->redirs);

			switch (node->type) {
				case NODE_LIST:			copy->list.items = list_items_clone(node->list.items);					break;
				case NODE_AND:
				case NODE_OR:																					break;
				case NODE_PIPELINE:		copy->pipeline.commands = pipe_items_clone(node->pipeline.commands);	break;
				case NODE_SIMPLE:
					copy->simple.assigns = word_clone(node->simple.assigns);
					copy->simple.words = word_clone(node->simple.words);
					break;
				case NODE_SUBSHELL:
				case NODE_GROUP:		copy->compound.body = node_clone(node->compound.body);					break;
				case NODE_IF:																					break;
				case NODE_WHILE:
				case NODE_UNTIL:
					copy->loop.condition = node_clone(node->loop.condition);
					copy->loop.body = node_clone(node->loop.body);
					break;
				case NODE_FOR:
				case NODE_SELECT:
					copy->for_loop.name = string_clone(node->for_loop.name);
					copy->for_loop.words = word_clone(node->for_loop.words);
					copy->for_loop.body = node_clone(node->for_loop.body);
					break;
				case NODE_CASE:
					copy->case_command.subject = word_clone(node->case_command.subject);
					copy->case_command.items = case_items_clone(node->case_command.items);
					break;
				case NODE_FUNCTION:
					copy->function.name = string_clone(node->function.name);
					copy->function.body = node_clone(node->function.body);
					break;
				case NODE_ARITH:		copy->arith.expression = string_clone(node->arith.expression);			break;
				case NODE_ARITH_FOR:
					copy->arith_for.init = string_clone(node->arith_for.init);
					copy->arith_for.condition = string_clone(node->arith_for.condition);
					copy->arith_for.step = string_clone(node->arith_for.step);
					copy->arith_for.body = node_clone(node->arith_for.body);
					break;
				case NODE_CONDITIONAL:	copy->conditional.expression = cond_clone(node->conditional.expression);	break;
				case NODE_COPROC:
					copy->coproc.name = string_clone(node->coproc.name);
					copy->coproc.body = node_clone(node->coproc.body);
					break;
			}
			return (copy);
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
