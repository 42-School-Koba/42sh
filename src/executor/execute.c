#pragma region "Includes"

	#include "executor/executor.h"
	#include "internal/shell.h"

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

	// Se ha pedido salir del shell o descartar el resto de la orden
	int executor_stopped(void) {
		return (shell.exit || shell.discard);
	}

#pragma endregion

#pragma region "List"

	// a; b & c. Hasta el control de trabajos (etapa 3), & se ejecuta en primer plano
	static void execute_list(const t_node *node) {
		for (const t_list_item *item = node->list.items; item && !executor_stopped(); item = item->next)
			execute(item->node);
	}

#pragma endregion

#pragma region "And Or"

	// a && b y a || b. La izquierda no cuenta como error
	static void execute_and_or(const t_node *node) {
		g_ignore_errors++;
		execute(node->binary.left);
		g_ignore_errors--;
		if (executor_stopped()) return;

		int succeeded = (shell.exit_code == 0);
		if ((node->type == NODE_AND) == succeeded) execute(node->binary.right);
	}

#pragma endregion

#pragma region "Pipeline"

	// Un solo comando, con ! delante o sin él. Los de varios comandos llegan en la etapa 3.
	// ! no cambia el código de un exit: ! exit 3 sale con 3, como en bash
	static void execute_pipeline(const t_node *node) {
		const t_pipe_item *commands = node->pipeline.commands;

		if (commands && commands->next) {
			error_print("pipeline: not implemented yet");
			shell.exit_code = 2;
			return;
		}

		// ! solo es un pipeline vacío, que acaba bien
		if (!commands) shell.exit_code = 0;
		if (node->pipeline.negate) g_ignore_errors++;
		if (commands) execute(commands->command);
		if (!node->pipeline.negate) return;

		g_ignore_errors--;
		if (!executor_stopped()) shell.exit_code = !shell.exit_code;
	}

#pragma endregion

#pragma region "Not Implemented"

	// Lo que llega en etapas posteriores avisa en vez de hacer algo a medias
	static void execute_not_implemented(const t_node *node) {
		const char *name = "command";

		switch (node->type) {
			case NODE_SUBSHELL:		name = "subshell";		break;
			case NODE_IF:			name = "if";			break;
			case NODE_WHILE:		name = "while";			break;
			case NODE_UNTIL:		name = "until";			break;
			case NODE_FOR:			name = "for";			break;
			case NODE_SELECT:		name = "select";		break;
			case NODE_CASE:			name = "case";			break;
			case NODE_FUNCTION:		name = "function";		break;
			case NODE_ARITH:		name = "((";			break;
			case NODE_ARITH_FOR:	name = "for ((";		break;
			case NODE_CONDITIONAL:	name = "[[";			break;
			case NODE_COPROC:		name = "coproc";		break;
			default:										break;
		}

		error_print("%s: not implemented yet", name);
		shell.exit_code = 2;
	}

#pragma endregion

#pragma region "Execute"

	static void execute_node(const t_node *node) {
		switch (node->type) {
			case NODE_LIST:			execute_list(node);							break;
			case NODE_AND:
			case NODE_OR:			execute_and_or(node);						break;
			case NODE_PIPELINE:		execute_pipeline(node);						break;
			case NODE_SIMPLE:		shell.exit_code = execute_simple(node);		break;
			case NODE_GROUP:		execute(node->compound.body);				break;
			default:				execute_not_implemented(node);				break;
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
	// simple las aplica execute_simple, porque las de un externo van en el hijo
	void execute(const t_node *node) {
		if (!node || executor_stopped()) return;

		if (node->redirs && node->type != NODE_SIMPLE)	execute_redirected(node);
		else											execute_node(node);
	}

#pragma endregion
