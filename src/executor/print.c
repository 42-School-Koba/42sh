#pragma region "Includes"

	#include "executor/executor.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

// El texto de una orden a partir del AST, como print_cmd.c de bash: el mismo formato para los
// trabajos (make_command_string) y para las funciones de type y declare -f
// (named_function_string), con las mismas sangrías, puntos y coma y heredocs

#pragma region "Printer"

	#define PRINT_INDENT		4
	#define PRINT_DEFERRED_MAX	64
	// Los nodos de a && b || c que caben sin reservar memoria
	#define SPINE_LOCAL			32

	typedef struct s_printer {
		t_text			out;
		int				indentation;
		int				amount;				// sangría de cada nivel: 4, o 0 al exportar
		int				inside_function;	// dentro de una definición: una orden por línea
		int				skip_indent;		// la siguiente orden ya está en su sitio
		int				was_heredoc;		// se acaba de escribir el cuerpo de un heredoc
		int				connection;			// dentro de ;, &, &&, || o |: los heredocs esperan al separador
		const t_redir	*deferred[PRINT_DEFERRED_MAX];
		int				deferred_count;
	} t_printer;

	static void print_node(t_printer *p, const t_node *node);
	static const t_node *unwrap(const t_node *node);

	#pragma region "Output"

		static void out(t_printer *p, const char *value) {
			text_append(&p->out, value, strlen(value));
		}

		static void out_number(t_printer *p, int number) {
			char buffer[32];

			snprintf(buffer, sizeof(buffer), "%d", number);
			out(p, buffer);
		}

		static void indent(t_printer *p, int amount) {
			for (; amount > 0; --amount) text_append_char(&p->out, ' ');
		}

		static void newline(t_printer *p, const char *value) {
			out(p, "\n");
			indent(p, p->indentation);
			out(p, value);
		}

		// Un ; salvo detrás de & o de un salto de línea
		static void semicolon(t_printer *p) {
			if (p->out.len && (p->out.value[p->out.len - 1] == '&' || p->out.value[p->out.len - 1] == '\n')) return;
			out(p, ";");
		}

		// Un texto sin los blancos de los extremos, como las palabras de (( )) en bash
		static void out_trimmed(t_printer *p, const char *value) {
			if (!value) return;

			size_t start = 0;
			size_t end = strlen(value);
			while (start < end && (value[start] == ' ' || value[start] == '\t' || value[start] == '\n')) start++;
			while (end > start && (value[end - 1] == ' ' || value[end - 1] == '\t' || value[end - 1] == '\n')) end--;
			text_append(&p->out, value + start, end - start);
		}

		static void out_words(t_printer *p, const t_word *word, const char *separator) {
			for (; word; word = word->next) {
				out(p, word->text);
				if (word->next) out(p, separator);
			}
		}

	#pragma endregion

	#pragma region "Heredocs"

		// Los cuerpos van detrás de la línea con todas las redirecciones
		static void heredoc_bodies(t_printer *p, const t_redir **heredocs, int count) {
			out(p, "\n");
			for (int i = 0; i < count; ++i) {
				out(p, heredocs[i]->heredoc->body);
				out(p, heredocs[i]->heredoc->delimiter);
				out(p, "\n");
			}
			p->was_heredoc = 1;
		}

		// Dentro de un separador, los cuerpos esperan a que se escriba
		static void deferred_heredocs(t_printer *p, const char *separator) {
			int print_separator = (separator && separator[0] && (separator[0] != ';' || separator[1]));

			if (print_separator) out(p, separator);
			if (p->deferred_count) {
				heredoc_bodies(p, p->deferred, p->deferred_count);
				if (print_separator) out(p, " ");
				p->deferred_count = 0;
			}
		}

		static void flush_deferred(t_printer *p, const char *separator) {
			if (p->deferred_count) deferred_heredocs(p, separator);
		}

		static void heredoc_header(t_printer *p, const t_redir *redir) {
			const t_heredoc *heredoc = redir->heredoc;

			if (redir->fd_variable) {
				out(p, "{");
				out(p, redir->fd_variable);
				out(p, "}");
			} else if (redir->fd > 0) {
				out_number(p, redir->fd);
			}
			out(p, (heredoc->strip_tabs) ? "<<-" : "<<");
			if (heredoc->expand) {
				out(p, heredoc->delimiter);
				return;
			}

			// Un delimitador con comillas se escribe entre comillas simples
			out(p, "'");
			for (const char *c = heredoc->delimiter; *c; ++c) {
				if (*c == '\'')	out(p, "'\\''");
				else			text_append_char(&p->out, *c);
			}
			out(p, "'");
		}

	#pragma endregion

	#pragma region "Redirections"

		// El descriptor de la izquierda, o {var}, si no es el de por defecto
		static void redir_left(t_printer *p, const t_redir *redir, int default_fd) {
			if (redir->fd_variable) {
				out(p, "{");
				out(p, redir->fd_variable);
				out(p, "}");
			} else if (redir->fd >= 0 && redir->fd != default_fd) {
				out_number(p, redir->fd);
			}
		}

		// <& y >&: con un número, bash escribe siempre el de la izquierda (1>&2, 0<&3, 1>&-)
		static void redir_dup(t_printer *p, const t_redir *redir, const char *op, int default_fd) {
			int left = (redir->fd >= 0) ? redir->fd : default_fd;

			if (redir->dup_kind == DUP_WORD) {
				if (redir->fd_variable || left != default_fd) redir_left(p, redir, -1);
				out(p, op);
				out(p, redir->target->text);
				return;
			}

			if (redir->fd_variable)	redir_left(p, redir, -1);
			else					out_number(p, left);
			if (redir->dup_kind == DUP_CLOSE) {
				out(p, ">&-");
				return;
			}
			out(p, op);
			out_number(p, redir->dup_fd);
			if (redir->dup_kind == DUP_MOVE) out(p, "-");
		}

		static void redirection(t_printer *p, const t_redir *redir) {
			switch (redir->type) {
				case REDIR_IN:			redir_left(p, redir, 0);	out(p, "< ");	break;
				case REDIR_OUT:			redir_left(p, redir, 1);	out(p, "> ");	break;
				case REDIR_APPEND:		redir_left(p, redir, 1);	out(p, ">> ");	break;
				case REDIR_CLOBBER:		redir_left(p, redir, 1);	out(p, ">| ");	break;
				case REDIR_IN_OUT:		redir_left(p, redir, 1);	out(p, "<> ");	break;
				case REDIR_HERESTRING:	redir_left(p, redir, 0);	out(p, "<<< ");	break;
				case REDIR_OUT_ALL:		out(p, "&> ");								break;
				case REDIR_APPEND_ALL:	out(p, "&>> ");								break;
				case REDIR_HEREDOC:		heredoc_header(p, redir);					return;
				case REDIR_DUP_IN:		redir_dup(p, redir, "<&", 0);				return;
				case REDIR_DUP_OUT:		redir_dup(p, redir, ">&", 1);				return;
			}
			// <> sin número es el 0, pero bash escribe el número salvo que sea el 1
			if (redir->type == REDIR_IN_OUT && redir->fd < 0 && !redir->fd_variable) {
				p->out.len -= 3;
				out(p, "0<> ");
			}
			out(p, redir->target->text);
		}

		// Todas en una línea, con los cuerpos de los heredocs detrás. Dentro de un separador,
		// los cuerpos esperan a que se escriba
		static void redirection_list(t_printer *p, const t_redir *redirs) {
			const t_redir	*heredocs[PRINT_DEFERRED_MAX];
			int				count = 0;

			p->was_heredoc = 0;
			for (const t_redir *redir = redirs; redir; redir = redir->next) {
				redirection(p, redir);
				if (redir->type == REDIR_HEREDOC && redir->heredoc && count < PRINT_DEFERRED_MAX) heredocs[count++] = redir;
				if (redir->next) out(p, " ");
			}
			if (!count) return;

			if (p->connection) {
				memcpy(p->deferred, heredocs, count * sizeof(t_redir *));
				p->deferred_count = count;
			} else {
				heredoc_bodies(p, heredocs, count);
			}
		}

	#pragma endregion

	#pragma region "Simple"

		static void print_simple(t_printer *p, const t_node *node) {
			int has_words = (node->simple.assigns || node->simple.words);

			out_words(p, node->simple.assigns, " ");
			if (node->simple.assigns && node->simple.words) out(p, " ");
			out_words(p, node->simple.words, " ");
			if (!node->redirs) return;
			if (has_words) out(p, " ");
			redirection_list(p, node->redirs);
		}

	#pragma endregion

	#pragma region "Connections"

		// a; b & c. Cada elemento es el segundo de un separador, como en el árbol de bash
		static void print_list(t_printer *p, const t_node *node) {
			const t_list_item *item = node->list.items;

			p->connection++;
			p->skip_indent++;
			print_node(p, item->node);
			for (; item; item = item->next) {
				const t_list_item *next = item->next;

				if (item->background) {
					deferred_heredocs(p, " &");
					if (next) {
						out(p, " ");
						p->skip_indent++;
					}
				} else if (next) {
					if (!p->deferred_count) {
						if (!p->was_heredoc)	out(p, ";");
						else					p->was_heredoc = 0;
					} else {
						deferred_heredocs(p, (p->inside_function) ? "" : ";");
					}
					if (p->inside_function) {
						out(p, "\n");
					} else {
						out(p, " ");
						p->skip_indent++;
					}
				}
				if (next) {
					print_node(p, next->node);
					flush_deferred(p, "");
				}
			}
			p->connection--;
		}

		static void print_and_or_level(t_printer *p, const t_node *node) {
			deferred_heredocs(p, (node->type == NODE_AND) ? " && " : " || ");
			if (node->binary.right) p->skip_indent++;
			print_node(p, node->binary.right);
			flush_deferred(p, "");
			p->connection--;
		}

		// a && b && c es un árbol que crece por la izquierda: se escribe en bucle, con lo mismo
		// que haría la recursión (cada nodo de dentro gasta el skip_indent que pone el de fuera),
		// porque con miles de operadores la pila se agotaría
		static void print_and_or(t_printer *p, const t_node *node) {
			const t_node	*local[SPINE_LOCAL];
			size_t			count = 0;
			const t_node	**spine = and_or_spine(node, local, SPINE_LOCAL, &count);
			if (!spine) return;

			p->connection += (int)count;
			p->skip_indent++;
			print_node(p, spine[count - 1]->binary.left);
			for (size_t i = count; i > 0; --i) print_and_or_level(p, spine[i - 1]);

			if (spine != local) free(spine);
		}

		// |& es | con 2>&1 detrás de las redirecciones del comando, como lo guarda bash
		static void print_pipeline(t_printer *p, const t_node *node) {
			if (node->pipeline.timed)	out(p, (node->pipeline.posix) ? "time -p " : "time ");
			if (node->pipeline.negate)	out(p, "! ");

			p->connection++;
			for (const t_pipe_item *item = node->pipeline.commands; item; item = item->next) {
				if (item != node->pipeline.commands) {
					deferred_heredocs(p, " |");
					out(p, " ");
				}
				p->skip_indent++;
				print_node(p, item->command);
				if (item->pipe_stderr) out(p, " 2>&1");
				if (item != node->pipeline.commands) flush_deferred(p, "");
			}
			p->connection--;
		}

	#pragma endregion

	#pragma region "Compounds"

		static void print_group(t_printer *p, const t_node *node) {
			out(p, "{ ");
			if (!p->inside_function) {
				p->skip_indent++;
			} else {
				out(p, "\n");
				p->indentation += p->amount;
			}
			print_node(p, node->compound.body);
			flush_deferred(p, "");
			if (p->inside_function) {
				out(p, "\n");
				p->indentation -= p->amount;
				indent(p, p->indentation);
			} else {
				semicolon(p);
				out(p, " ");
			}
			out(p, "}");
		}

		static void print_subshell(t_printer *p, const t_node *node) {
			out(p, "( ");
			p->skip_indent++;
			print_node(p, node->compound.body);
			flush_deferred(p, "");
			out(p, " )");
		}

		// elif se escribe como bash: un if dentro del else, con su fi. Los ifs de los elif se
		// escriben en bucle, con lo mismo que haría la recursión, y al final se cierran todos
		static void print_if(t_printer *p, const t_node *node) {
			size_t nested = 0;

			while (1) {
				out(p, "if ");
				p->skip_indent++;
				print_node(p, node->branch.condition);
				semicolon(p);
				out(p, " then\n");
				p->indentation += p->amount;
				print_node(p, node->branch.then_body);
				flush_deferred(p, "");
				p->indentation -= p->amount;

				const t_node *else_body = node->branch.else_body;
				if (!else_body) break;
				semicolon(p);
				newline(p, "else\n");
				p->indentation += p->amount;

				const t_node *inner = unwrap(else_body);
				if (!inner || inner->type != NODE_IF || inner->redirs) {
					print_node(p, else_body);
					flush_deferred(p, "");
					p->indentation -= p->amount;
					break;
				}

				// Lo que haría print_node con el if de dentro
				if (p->skip_indent)	p->skip_indent--;
				else				indent(p, p->indentation);
				node = inner;
				nested++;
			}

			semicolon(p);
			newline(p, "fi");
			for (; nested > 0; --nested) {
				flush_deferred(p, "");
				p->indentation -= p->amount;
				semicolon(p);
				newline(p, "fi");
			}
		}

		static void print_while(t_printer *p, const t_node *node) {
			out(p, (node->type == NODE_UNTIL) ? "until " : "while ");
			p->skip_indent++;
			print_node(p, node->loop.condition);
			flush_deferred(p, "");
			semicolon(p);
			out(p, " do\n");
			p->indentation += p->amount;
			print_node(p, node->loop.body);
			flush_deferred(p, "");
			p->indentation -= p->amount;
			semicolon(p);
			newline(p, "done");
		}

		// for y select. Sin in, bash guarda "$@"
		static void print_for(t_printer *p, const t_node *node) {
			out(p, (node->type == NODE_SELECT) ? "select " : "for ");
			out(p, node->for_loop.name);
			out(p, " in ");
			if (node->for_loop.has_in)	out_words(p, node->for_loop.words, " ");
			else						out(p, "\"$@\"");
			out(p, ";");
			newline(p, "do\n");
			p->indentation += p->amount;
			print_node(p, node->for_loop.body);
			flush_deferred(p, "");
			semicolon(p);
			p->indentation -= p->amount;
			newline(p, "done");
		}

		static void print_arith_for(t_printer *p, const t_node *node) {
			out(p, "for ((");
			out_trimmed(p, node->arith_for.init);
			out(p, "; ");
			out_trimmed(p, node->arith_for.condition);
			out(p, "; ");
			out_trimmed(p, node->arith_for.step);
			out(p, "))");
			newline(p, "do\n");
			p->indentation += p->amount;
			print_node(p, node->arith_for.body);
			flush_deferred(p, "");
			semicolon(p);
			p->indentation -= p->amount;
			newline(p, "done");
		}

		static void print_case(t_printer *p, const t_node *node) {
			out(p, "case ");
			out(p, node->case_command.subject->text);
			out(p, " in ");

			p->indentation += p->amount;
			for (const t_case_item *item = node->case_command.items; item; item = item->next) {
				newline(p, "");
				out_words(p, item->patterns, " | ");
				out(p, ")\n");
				p->indentation += p->amount;
				print_node(p, item->body);
				p->indentation -= p->amount;
				flush_deferred(p, "");
				if (item->terminator == TOKEN_SEMI_AMP)			newline(p, ";&");
				else if (item->terminator == TOKEN_DSEMI_AMP)	newline(p, ";;&");
				else											newline(p, ";;");
			}
			p->indentation -= p->amount;
			newline(p, "esac");
		}

		static void print_arith(t_printer *p, const t_node *node) {
			out(p, "(( ");
			out_trimmed(p, node->arith.expression);
			out(p, " ))");
		}

		#pragma region "Conditional"

			static void print_cond(t_printer *p, const t_cond *cond, int parenthesize);

			// !, un operador unario o uno binario
			static void print_cond_term(t_printer *p, const t_cond *cond) {
				switch (cond->type) {
					case COND_NOT:
						out(p, "! ");
						print_cond(p, cond->first, cond->first && (cond->first->type == COND_AND || cond->first->type == COND_OR));
						break;
					case COND_UNARY:
						out(p, cond->operator);
						out(p, " ");
						out(p, cond->left->text);
						break;
					case COND_BINARY:
						out(p, cond->left->text);
						out(p, " ");
						out(p, cond->operator);
						out(p, " ");
						out(p, cond->right->text);
						break;
					default:
						break;
				}
			}

			// El árbol de [[ ]] no guarda los paréntesis: se ponen donde hacen falta. a && b && c
			// crece por second, como lo construye el parser, y se escribe en bucle: con miles de
			// operadores la recursión agotaría la pila. Solo se baja por recursión en lo que va
			// entre paréntesis, que el parser limita
			static void print_cond(t_printer *p, const t_cond *cond, int parenthesize) {
				if (!cond) return;
				if (parenthesize) out(p, "( ");

				while (cond && (cond->type == COND_AND || cond->type == COND_OR)) {
					const int		is_and = (cond->type == COND_AND);
					const t_cond	*second = cond->second;

					print_cond(p, cond->first, is_and && cond->first && cond->first->type == COND_OR);
					if (is_and)	out(p, " && ");
					else		out(p, " || ");

					if (is_and && second && second->type == COND_OR) {
						print_cond(p, second, 1);
						second = NULL;
					}
					cond = second;
				}
				if (cond) print_cond_term(p, cond);

				if (parenthesize) out(p, " )");
			}

		#pragma endregion

		static void print_conditional(t_printer *p, const t_node *node) {
			out(p, "[[ ");
			print_cond(p, node->conditional.expression, 0);
			out(p, " ]]");
		}

		static void print_coproc(t_printer *p, const t_node *node) {
			out(p, "coproc ");
			out(p, (node->coproc.name) ? node->coproc.name : "COPROC");
			out(p, " ");
			p->skip_indent++;
			print_node(p, node->coproc.body);
		}

	#pragma endregion

	#pragma region "Function"

		// Las redirecciones de la definición van detrás de la llave de cierre, que va con la
		// sangría de fuera (al exportar, bash la pone a 0)
		static void print_function_body(t_printer *p, const t_node *body, int closing) {
			const t_redir *redirs = NULL;

			if (body && body->type == NODE_GROUP) {
				redirs = body->redirs;
				body = body->compound.body;
			}
			p->inside_function++;
			p->indentation += p->amount;
			print_node(p, body);
			flush_deferred(p, "");
			p->indentation -= p->amount;
			p->inside_function--;

			p->indentation = closing;
			if (redirs) {
				newline(p, "} ");
				redirection_list(p, redirs);
			} else {
				newline(p, "}");
			}
		}

		// Una definición dentro de otra orden, como bash fuera del modo POSIX
		// En modo POSIX sin function delante, como print_function_def de bash
		static void print_function_definition(t_printer *p, const t_node *node) {
			if (!shell.options.posix) out(p, "function ");
			out(p, node->function.name);
			out(p, " () \n");
			indent(p, p->indentation);
			out(p, "{ \n");
			print_function_body(p, node->function.body, p->indentation);
		}

	#pragma endregion

	#pragma region "Node"

		// Una lista de un elemento y un pipeline de un comando son ese elemento
		static const t_node *unwrap(const t_node *node) {
			while (node && !node->redirs) {
				if (node->type == NODE_LIST && node->list.items && !node->list.items->next && !node->list.items->background) {
					node = node->list.items->node;
				} else if (node->type == NODE_PIPELINE && node->pipeline.commands && !node->pipeline.commands->next
					&& !node->pipeline.negate && !node->pipeline.timed && !node->pipeline.commands->pipe_stderr) {
					node = node->pipeline.commands->command;
				} else {
					break;
				}
			}
			return (node);
		}

		static void print_node(t_printer *p, const t_node *node) {
			node = unwrap(node);
			if (!node) return;

			if (p->skip_indent)	p->skip_indent--;
			else				indent(p, p->indentation);

			switch (node->type) {
				case NODE_LIST:			print_list(p, node);					break;
				case NODE_AND:
				case NODE_OR:			print_and_or(p, node);					break;
				case NODE_PIPELINE:		print_pipeline(p, node);				break;
				case NODE_SIMPLE:		print_simple(p, node);					return;
				case NODE_SUBSHELL:		print_subshell(p, node);				break;
				case NODE_GROUP:		print_group(p, node);					break;
				case NODE_IF:			print_if(p, node);						break;
				case NODE_WHILE:
				case NODE_UNTIL:		print_while(p, node);					break;
				case NODE_FOR:
				case NODE_SELECT:		print_for(p, node);						break;
				case NODE_CASE:			print_case(p, node);					break;
				case NODE_FUNCTION:		print_function_definition(p, node);		break;
				case NODE_ARITH:		print_arith(p, node);					break;
				case NODE_ARITH_FOR:	print_arith_for(p, node);				break;
				case NODE_CONDITIONAL:	print_conditional(p, node);				break;
				case NODE_COPROC:		print_coproc(p, node);					break;
			}

			if (node->redirs) {
				out(p, " ");
				redirection_list(p, node->redirs);
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "Public"

	// La orden en el formato de los trabajos de bash. Los bucles y los if ocupan varias líneas
	char *node_text(const t_node *node) {
		t_printer p;

		memset(&p, 0, sizeof(t_printer));
		p.amount = PRINT_INDENT;
		print_node(&p, node);
		flush_deferred(&p, "");
		if (!p.out.len) text_append(&p.out, "", 0);
		return (text_take(&p.out));
	}

	// Las palabras reservadas como nombre de función llevan function delante
	static int is_reserved(const char *name) {
		static const char *reserved[] = {
			"if", "then", "else", "elif", "fi", "case", "esac", "for", "select", "while", "until",
			"do", "done", "in", "function", "time", "{", "}", "!", "[[", "]]", "coproc", NULL
		};

		for (int i = 0; reserved[i]; ++i)
			if (!strcmp(reserved[i], name)) return (1);
		return (0);
	}

	// Una función como la escriben type y declare -f
	char *function_text(const char *name, const t_node *body) {
		t_printer p;

		memset(&p, 0, sizeof(t_printer));
		p.amount = PRINT_INDENT;
		if (is_reserved(name)) out(&p, "function ");
		out(&p, name);
		out(&p, " () \n{ \n");
		print_function_body(&p, body, 0);
		return (text_take(&p.out));
	}

	// El valor de BASH_FUNC_nombre%% para el entorno de los hijos, como bash: en una línea por
	// orden con un solo espacio de sangría, "() {  orden;\n orden\n}"
	char *function_export_text(const t_node *body) {
		t_printer p;

		memset(&p, 0, sizeof(t_printer));
		p.amount = 0;
		p.indentation = 1;
		out(&p, "() { ");
		print_function_body(&p, body, 0);
		return (text_take(&p.out));
	}

#pragma endregion
