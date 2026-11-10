#pragma region "Includes"

	#include "executor/executor.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <errno.h>
	#include <fcntl.h>
	#include <signal.h>
	#include <stdio.h>
	#include <string.h>
	#include <unistd.h>

#pragma endregion

#pragma region "Pipestatus"

	// PIPESTATUS con el código de cada comando del último pipeline en primer plano
	void pipestatus_set(const int *codes, int count) {
		char number[16];

		variable_unset(shell.env, "PIPESTATUS", 0);
		for (int i = 0; i < count; ++i) {
			snprintf(number, sizeof(number), "%d", codes[i]);
			variable_array_set(shell.env, "PIPESTATUS", i, number, 0, 0);
		}
	}

#pragma endregion

#pragma region "Subshell"

	// ( lista ) en un hijo, con sus redirecciones
	void execute_subshell(const t_node *node) {
		pid_t pid = spawn();

		if (pid < 0) {
			shell.exit_code = 1;
			return;
		}
		if (pid == 0) execute_in_child(node, 0);

		t_child child = { .pid = pid, .node = node };
		if (wait_status(pid, &child.status)) {
			shell.exit_code = 1;
			return;
		}
		signal_report(&child, 1, 0);
		shell.exit_code = status_code(child.status);

		int code = shell.exit_code;
		pipestatus_set(&code, 1);
	}

#pragma endregion

#pragma region "Background"

	// a &. Sin control de trabajos, como un script de bash: el hijo ignora SIGINT y SIGQUIT y su
	// entrada es /dev/null salvo que la redirija él mismo. $! guarda su PID
	void execute_background(const t_node *node) {
		pid_t pid = spawn();

		if (pid < 0) {
			shell.exit_code = 1;
			return;
		}

		if (pid == 0) {
			signal(SIGINT, SIG_IGN);
			signal(SIGQUIT, SIG_IGN);

			int null_fd = open("/dev/null", O_RDONLY);
			if (null_fd >= 0 && null_fd != STDIN_FILENO) {
				dup2(null_fd, STDIN_FILENO);
				close(null_fd);
			}
			execute_in_child(node, 1);
		}

		shell.last_background = pid;
		background_add(pid, node);
		shell.exit_code = 0;
	}

#pragma endregion

#pragma region "Pipeline"

	#pragma region "Run"

		// Los hijos de un pipeline. Va en la pila de limpieza: un hijo lo libera al salir
		typedef struct s_pipeline_run {
			t_child		*children;
			int			*codes;
			int			count;
			t_cleanup	cleanup;
		} t_pipeline_run;

		static void pipeline_release(void *data) {
			t_pipeline_run *run = data;

			free(run->children);
			free(run->codes);
			run->children = NULL;
			run->codes = NULL;
		}

	#pragma endregion

	#pragma region "Pipe"

		// Una tubería con los dos extremos por encima de stderr: si stdin o stdout están cerrados,
		// pipe devolvería justo ese número y el hijo lo cerraría al moverlo
		static int pipe_open(int fds[2]) {
			if (pipe(fds)) {
				error_print("pipe error: %s", strerror(errno));
				return (1);
			}

			for (int i = 0; i < 2; ++i) {
				if (fds[i] > STDERR_FILENO) {
					fcntl(fds[i], F_SETFD, FD_CLOEXEC);
					continue;
				}
				int moved = fcntl(fds[i], F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
				close(fds[i]);
				fds[i] = moved;
			}
			if (fds[0] >= 0 && fds[1] >= 0) return (0);

			error_print("pipe error: %s", strerror(errno));
			if (fds[0] >= 0) close(fds[0]);
			if (fds[1] >= 0) close(fds[1]);
			return (1);
		}

	#pragma endregion

	#pragma region "Child"

		// |& es un 2>&1 que va detrás de las redirecciones del propio comando, como en bash:
		// ls /nope 2>/dev/null |& cat muestra el error. Se añade al AST del hijo, que es su copia,
		// y se libera con él
		static void append_stderr_redirection(t_node *command) {
			t_redir *redir = calloc(1, sizeof(t_redir));
			if (!redir) child_exit(1);

			redir->type = REDIR_DUP_OUT;
			redir->fd = STDERR_FILENO;
			redir->dup_kind = DUP_FD;
			redir->dup_fd = STDOUT_FILENO;
			redir->line = command->line;

			t_redir **last = &command->redirs;
			while (*last) last = &(*last)->next;
			*last = redir;
		}

		// En el hijo: la entrada viene de la tubería anterior y la salida va a la siguiente
		static void pipeline_child(const t_pipe_item *item, int input, const int output[2]) {
			if (input >= 0) {
				dup2(input, STDIN_FILENO);
				close(input);
			}
			if (output[1] >= 0) {
				dup2(output[1], STDOUT_FILENO);
				close(output[1]);
				close(output[0]);
			}
			if (item->pipe_stderr) append_stderr_redirection(item->command);
			execute_in_child(item->command, 0);
		}

	#pragma endregion

	#pragma region "Start"

		// Crea un hijo por comando, unidos por tuberías. Devuelve cuántos ha creado: si falla un
		// pipe o un fork, los que ya corren se esperan igual
		static int pipeline_start(const t_node *node, t_pipeline_run *run) {
			int input = -1;
			int started = 0;

			for (const t_pipe_item *item = node->pipeline.commands; item; item = item->next) {
				int output[2] = { -1, -1 };
				if (item->next && pipe_open(output)) break;

				pid_t pid = spawn();
				if (pid == 0) pipeline_child(item, input, output);

				if (input >= 0) close(input);
				if (output[1] >= 0) close(output[1]);
				input = output[0];
				if (pid < 0) break;

				run->children[started].pid = pid;
				run->children[started].node = item->command;
				started++;
			}

			if (input >= 0) close(input);
			return (started);
		}

	#pragma endregion

	#pragma region "Wait"

		// Espera a todos y deja el código: el del último, o con pipefail el del último que falla.
		// Si no se han podido crear todos, el pipeline falla con 1
		static int pipeline_wait(t_pipeline_run *run, int started) {
			int deciding = -1;

			for (int i = 0; i < started; ++i) {
				if (wait_status(run->children[i].pid, &run->children[i].status)) run->children[i].status = 1 << 8;
				run->codes[i] = status_code(run->children[i].status);
				if (!shell.options.pipefail || run->codes[i]) deciding = i;
			}
			for (int i = started; i < run->count; ++i) {
				run->children[i].status = 1 << 8;
				run->codes[i] = 1;
				deciding = i;
			}

			if (deciding < 0) return (0);
			if (deciding < started) signal_report(run->children, started, deciding);
			return (run->codes[deciding]);
		}

	#pragma endregion

	// a | b |& c: todos los comandos en hijos, también el último, como bash sin lastpipe
	int pipeline_run(const t_node *node) {
		t_pipeline_run run = {0};

		for (const t_pipe_item *item = node->pipeline.commands; item; item = item->next) run.count++;
		cleanup_push(&run.cleanup, pipeline_release, &run);

		run.children = calloc(run.count, sizeof(t_child));
		run.codes = calloc(run.count, sizeof(int));
		if (!run.children || !run.codes) {
			cleanup_pop(&run.cleanup);
			pipeline_release(&run);
			error_print("pipeline: %s", strerror(ENOMEM));
			return (1);
		}

		int started = pipeline_start(node, &run);
		int exit_code = pipeline_wait(&run, started);
		pipestatus_set(run.codes, run.count);

		cleanup_pop(&run.cleanup);
		pipeline_release(&run);
		return (exit_code);
	}

#pragma endregion
