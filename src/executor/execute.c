#pragma region "Includes"

	#include "executor/executor.h"
	#include "expansion/expansion.h"
	#include "terminal/terminal.h"
	#include "internal/shell.h"
	#include "internal/trap.h"
	#include "internal/cleanup.h"

	#include <signal.h>
	#include <stdlib.h>
	#include <unistd.h>

#pragma endregion

#pragma region "Variables"

	// Profundidad de los sitios donde un fallo no cuenta como error: la izquierda de && y ||
	// y lo que va detrás de !. Ahí un builtin especial que falla no termina el shell en modo
	// POSIX, y más adelante set -e tampoco
	static int g_ignore_errors;

#pragma endregion

#pragma region "Ignoring Errors"

	int executor_ignoring_errors(void) {
		return (g_ignore_errors > 0);
	}

	// Las condiciones de if, while y until tampoco cuentan
	void executor_ignore_errors(int delta) {
		g_ignore_errors += delta;
	}

	// Se ha pedido salir del shell o descartar el resto de la orden, Ctrl+C ha cortado la línea,
	// o break, continue o return están saliendo de un bucle, una función o un .
	int executor_stopped(void) {
		return (shell.exit || shell.discard || shell.interrupted || shell.breaking || shell.continuing || shell.returning);
	}

#pragma endregion

#pragma region "Checkpoint"

	// Entre orden y orden: se recogen los hijos que han cambiado y se atienden las señales. Los
	// avisos de los trabajos van antes del prompt en modo interactivo, y si no en los puntos de
	// bash (jobs_notify_point). Un SIGINT corta la línea en modo interactivo y termina un shell
	// no interactivo, como bash
	void executor_checkpoint(void) {
		jobs_reap();
		if (terminal.pending_hangup) shell_hangup();

		if (terminal.pending_interrupt) {
			terminal.pending_interrupt = 0;
			if (!shell.interactive) {
				shell_die_by_signal(SIGINT);
				return;
			}
			// El terminal ya ha escrito ^C: falta el salto de línea, como bash
			write(STDERR_FILENO, "\n", 1);
			shell.interrupted = 1;
			shell.exit_code = 128 + SIGINT;
		}
		if (traps_pending()) traps_run_pending();
	}

	// La trampa ERR y set -e, cuando un comando simple, un subshell o un pipeline fallan fuera
	// de los sitios donde un fallo no cuenta: las condiciones, la izquierda de && y || y detrás
	// de !. Como bash, primero la trampa y después la salida. err_trap: si la trampa ERR puede
	// saltar; en un comando simple, si estaba puesta antes de ejecutarlo
	static void check_failure(int err_trap) {
		if (!shell.exit_code || executor_ignoring_errors() || executor_stopped()) return;

		int exit_code = shell.exit_code;
		if (err_trap) trap_run_err();
		if (shell.options.errexit && !shell.exit) {
			shell.exit_code = exit_code;
			shell.exit = 1;
		}
	}

#pragma endregion

#pragma region "List"

	// a; b & c. Después de cada elemento se recogen los procesos en segundo plano que han
	// terminado, para avisar de los que ha matado una señal
	static void execute_list(const t_node *node) {
		for (const t_list_item *item = node->list.items; item && !executor_stopped(); item = item->next) {
			if (item->background)	execute_background(item->node);
			else					execute(item->node);
			executor_checkpoint();
		}
	}

#pragma endregion

#pragma region "And Or"

	// Los nodos de a && b || c que caben sin reservar memoria
	#define SPINE_LOCAL		32

	// a && b y a || b. La izquierda no cuenta como error. a && b && c es un árbol que crece por
	// la izquierda: se recorre en bucle desde abajo, con lo mismo que haría la recursión, porque
	// con miles de operadores la pila se agotaría (bash se cae con SIGSEGV). Ejecuta todo salvo
	// la derecha del nodo de arriba, y devuelve si hay que ejecutarla
	static int and_or_chain(const t_node *node) {
		const t_node	*local[SPINE_LOCAL];
		size_t			count = 0;
		const t_node	**spine = and_or_spine(node, local, SPINE_LOCAL, &count);

		if (!spine) {
			error_print("cannot allocate memory");
			shell.exit_code = 1;
			return (0);
		}

		// Un exit en mitad de la cadena no puede dejar el array sin liberar
		t_cleanup cleanup;
		if (spine != local) cleanup_push(&cleanup, free, spine);

		int mark = process_mark();
		g_ignore_errors++;
		execute(spine[count - 1]->binary.left);
		for (size_t i = count - 1; i > 0 && !executor_stopped(); --i) {
			int succeeded = (shell.exit_code == 0);
			if ((spine[i]->type == NODE_AND) == succeeded) execute(spine[i]->binary.right);
			process_close(mark);
		}
		g_ignore_errors--;

		if (spine != local) {
			cleanup_pop(&cleanup);
			free(spine);
		}
		if (executor_stopped()) return (0);
		return ((node->type == NODE_AND) == (shell.exit_code == 0));
	}

	static void execute_and_or(const t_node *node) {
		if (and_or_chain(node)) execute(node->binary.right);
	}

#pragma endregion

#pragma region "Pipeline"

	// [time [-p]] [!] a | b. Un solo comando se ejecuta en el shell, y varios en hijos. time
	// mide todo el pipeline y escribe en el stderr del shell. ! no cambia el código de un exit:
	// ! exit 3 sale con 3, como en bash
	static void execute_pipeline(const t_node *node) {
		const t_pipe_item	*commands = node->pipeline.commands;
		struct timespec		start;
		struct rusage		self, children;

		if (node->pipeline.timed) time_start(&start, &self, &children);

		// ! solo es un pipeline vacío, que acaba bien
		if (!commands) shell.exit_code = 0;
		if (node->pipeline.negate) g_ignore_errors++;
		if (commands && commands->next) {
			shell.exit_code = pipeline_run(node, 0);
			check_failure(1);
		} else if (commands) {
			execute(commands->command);
		}
		if (node->pipeline.negate) g_ignore_errors--;

		if (node->pipeline.timed) time_report(&start, &self, &children, node->pipeline.posix);
		if (node->pipeline.negate && !executor_stopped()) shell.exit_code = !shell.exit_code;
	}

#pragma endregion

#pragma region "In Child"

	#pragma region "Only Command"

		// Lo que de verdad hay que ejecutar: una lista de un solo elemento en primer plano es ese
		// elemento, y un pipeline de un comando sin ! ni time es ese comando
		static const t_node *only_command(const t_node *node) {
			while (node && !node->redirs) {
				const t_list_item *items = (node->type == NODE_LIST) ? node->list.items : NULL;
				const t_pipe_item *commands = (node->type == NODE_PIPELINE) ? node->pipeline.commands : NULL;

				if (items && !items->next && !items->background) {
					node = items->node;
				} else if (commands && !commands->next && !node->pipeline.negate && !node->pipeline.timed) {
					node = commands->command;
				} else {
					break;
				}
			}
			return (node);
		}

	#pragma endregion

	#pragma region "Last Command"

		// Lo último que hace un hijo: el último comando de una lista o de && y ||, si llega a
		// ejecutarse, sustituye al hijo en vez de crear otro, como optimize_subshell_command de
		// bash. Un comando externo hace execve; lo demás se ejecuta y el hijo sale
		static void execute_last(const t_node *node) __attribute__((noreturn));
		static void execute_last(const t_node *node) {
			node = only_command(node);
			if (!node) child_exit(shell.exit_code);

			if (node->type == NODE_SIMPLE) execute_simple_in_place(node, 1);

			if (node->type == NODE_LIST && !node->redirs) {
				const t_list_item *item = node->list.items;
				for (; item->next && !executor_stopped(); item = item->next) {
					if (item->background)	execute_background(item->node);
					else					execute(item->node);
					executor_checkpoint();
				}
				if (!item->background && !executor_stopped()) execute_last(item->node);
			} else if ((node->type == NODE_AND || node->type == NODE_OR) && !node->redirs) {
				if (and_or_chain(node)) execute_last(node->binary.right);
			} else {
				execute(node);
			}
			child_exit(shell.exit_code);
		}

	#pragma endregion

	// En un hijo que ya no va a hacer nada más, como el de un pipeline, un subshell o un &. Un
	// subshell aplica sus redirecciones y ejecuta su cuerpo sin crear otro proceso. Todo cuenta
	// como un subshell más (BASH_SUBSHELL) salvo un comando simple de un pipeline
	void execute_in_child(const t_node *node, int async) {
		node = only_command(node);
		if (async || !node || node->type != NODE_SIMPLE) subshell_enter();
		// Un compuesto en un hijo recoge sus propios descartes, como execute_in_subshell de
		// bash; un comando simple, como su padre
		if (node && node->type != NODE_SIMPLE) shell.discard_in_text = 0;

		if (node && node->type == NODE_SIMPLE) execute_simple_in_place(node, 0);
		if (node && node->type == NODE_SUBSHELL) {
			if (redirect_apply(node->redirs, NULL)) child_exit(1);
			node = node->compound.body;
		}
		execute_last(node);
	}

#pragma endregion

#pragma region "Execute"

	// Un comando simple en el shell deja también PIPESTATUS, como un pipeline de uno. La trampa
	// ERR salta si estaba puesta antes de ejecutarlo, como el was_error_trap de bash: la que
	// pone una función no salta por su propia llamada
	static void execute_simple_status(const t_node *node) {
		int err_trap = trap_is_set(TRAP_ERR);
		shell.exit_code = execute_simple(node);
		if (executor_stopped()) return;

		int code = shell.exit_code;
		pipestatus_set(&code, 1);
		check_failure(err_trap);
	}

	static void execute_subshell_status(const t_node *node) {
		execute_subshell(node);
		check_failure(1);
	}

	static void execute_node(const t_node *node) {
		switch (node->type) {
			case NODE_LIST:			execute_list(node);							break;
			case NODE_AND:
			case NODE_OR:			execute_and_or(node);						break;
			case NODE_PIPELINE:		execute_pipeline(node);						break;
			case NODE_SIMPLE:		execute_simple_status(node);				break;
			case NODE_SUBSHELL:		execute_subshell_status(node);				break;
			case NODE_GROUP:		execute(node->compound.body);				break;
			case NODE_IF:			execute_if(node);							break;
			case NODE_WHILE:
			case NODE_UNTIL:		execute_while(node);						break;
			case NODE_FOR:			execute_for(node);							break;
			case NODE_SELECT:		execute_select(node);						break;
			case NODE_CASE:			execute_case(node);							break;
			case NODE_FUNCTION:		execute_function_definition(node);			break;
			case NODE_COPROC:		execute_coproc(node);						break;
			case NODE_ARITH:		execute_arith(node);	check_failure(1);	break;
			case NODE_ARITH_FOR:	execute_arith_for(node);					break;
			case NODE_CONDITIONAL:	execute_conditional(node);	check_failure(1);	break;
		}
	}

	// Un compuesto con redirecciones detrás se ejecuta con ellas, y al terminar se restauran.
	// Si una falla, no se ejecuta y deja 1
	static void execute_redirected(const t_node *node) {
		t_redirections undo;

		redirect_begin(&undo, REDIRECT_DEFAULT);
		if (redirect_apply(node->redirs, &undo))	shell.exit_code = 1;
		else										execute_node(node);
		redirect_restore(&undo);
	}

	// Punto de entrada de todo lo que se ejecuta. Deja el resultado en shell.exit_code y no hace
	// nada si se ha pedido salir del shell o descartar la orden. Las redirecciones de un comando
	// simple las aplica execute_simple, porque las de un externo van en el hijo, y las de un
	// subshell el propio hijo
	// Las sustituciones de procesos que cree la orden se cierran al terminar, como en bash
	void execute(const t_node *node) {
		if (!node || executor_stopped()) return;
		// set -n para todo lo que queda, también el resto de la línea, como execute_command_internal
		if (shell.options.noexec) return;

		// Lo que ejecuta un builtin, como eval o ., ya no es el builtin: sus errores siguen
		// gnu_errfmt
		int outer_running = shell.builtin_running;
		shell.builtin_running = 0;
		int mark = process_mark();
		if (node->type == NODE_SUBSHELL)					execute_subshell_status(node);
		else if (node->redirs && node->type != NODE_SIMPLE)	execute_redirected(node);
		else											execute_node(node);
		process_close(mark);
		shell.builtin_running = outer_running;
	}

#pragma endregion
