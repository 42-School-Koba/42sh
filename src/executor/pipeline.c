#pragma region "Includes"

	#include "executor/executor.h"
	#include "terminal/terminal.h"
	#include "internal/shell.h"
	#include "internal/descriptor.h"
	#include "internal/trap.h"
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

#pragma region "Background Child"

	// Sin control de trabajos, como en un script de bash, lo que va en segundo plano ignora
	// SIGINT y SIGQUIT, y el primer comando lee de /dev/null salvo que redirija su entrada.
	// Con control de trabajos tiene su propio grupo y el terminal ya no le manda nada
	static void background_child(int job_control, int first) {
		if (job_control) return;

		signal_async_ignore();
		if (!first) return;

		int null_fd = open("/dev/null", O_RDONLY);
		if (null_fd >= 0 && null_fd != STDIN_FILENO) {
			dup2(null_fd, STDIN_FILENO);
			close(null_fd);
		}
	}

#pragma endregion

#pragma region "Subshell"

	// ( lista ) en un hijo, con sus redirecciones. Es un trabajo en primer plano
	void execute_subshell(const t_node *node) {
		t_job *job = job_start(1);
		if (!job) {
			shell.exit_code = 1;
			return;
		}

		pid_t pid = job_spawn(job);
		if (pid < 0) {
			job_abandon(job);
			return;
		}
		if (pid == 0) execute_in_child(node, 0);

		job_add_process(job, pid, node_text(node));
		shell.exit_code = job_wait(job, NULL);

		int code = shell.exit_code;
		pipestatus_set(&code, 1);
	}

#pragma endregion

#pragma region "Background"

	// Un pipeline de varios comandos sin ! ni time es un trabajo con un proceso por comando,
	// como en bash. Lo demás va en un solo hijo
	static int is_plain_pipeline(const t_node *node) {
		if (node->type != NODE_PIPELINE || node->pipeline.negate || node->pipeline.timed) return (0);
		return (node->pipeline.commands && node->pipeline.commands->next);
	}

	// La primera palabra empieza por %, quizá entre comillas
	static int is_job_word(const t_node *node) {
		const t_word *word = node->simple.words;
		if (!word || !word->text) return (0);

		const char *text = word->text;
		while (*text == '"' || *text == '\'') text++;
		return (*text == '%');
	}

	// a &: un trabajo en segundo plano. $! guarda el PID de su último proceso
	void execute_background(const t_node *node) {
		if (is_plain_pipeline(node)) {
			shell.exit_code = pipeline_run(node, 1);
			return;
		}

		// %trabajo &: bg en el shell, como en bash, que lo mira antes de crear el hijo. Se mira
		// el texto de la palabra, sin expandirla dos veces
		if (node->type == NODE_SIMPLE && is_job_word(node)) {
			shell.exit_code = execute_async_job_word(node);
			return;
		}

		// La trampa DEBUG de un comando simple va en el shell, antes del fork, como en bash: el
		// hijo lo ejecuta en su sitio, sin volver a pasar por ella. Si extdebug lo salta, no se
		// crea el trabajo, como en bash
		if (node->type == NODE_SIMPLE) {
			bash_command_set(node_text(node));
			int skip = trap_run_debug();
			if (executor_stopped()) return;
			if (skip) {
				shell.exit_code = 0;
				return;
			}
		}

		int		job_control = job_control_active();
		t_job	*job = job_start(0);
		if (!job) {
			shell.exit_code = 1;
			return;
		}

		pid_t pid = job_spawn(job);
		if (pid < 0) {
			job_abandon(job);
			return;
		}
		if (pid == 0) {
			background_child(job_control, 1);
			execute_in_child(node, 1);
		}

		job_add_process(job, pid, node_text(node));
		job_background(job);
		shell.exit_code = 0;
	}

#pragma endregion

#pragma region "Pipeline"

	#pragma region "Pipe"

		// Una tubería con los dos extremos por encima de stderr: si stdin o stdout están cerrados,
		// pipe devolvería justo ese número y el hijo lo cerraría al moverlo
		// Como bash, sin pipe la orden no sigue: un script termina y el modo interactivo vuelve
		// al prompt, con 1 + 128
		static int pipe_error(void) {
			error_print_system("pipe error: %s", strerror(errno));
			shell.exit_code = 1;
			executor_throw_to_top();
			return (1);
		}

		static int pipe_open(int fds[2]) {
			if (pipe(fds)) return (pipe_error());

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

			int error = errno;
			if (fds[0] >= 0) close(fds[0]);
			if (fds[1] >= 0) close(fds[1]);
			errno = error;
			return (pipe_error());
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

		// La trampa DEBUG de un comando del pipeline, con las tuberías abiertas apuntadas en el
		// registro de descriptores: un hijo que cree la trampa (un subshell, una sustitución) las
		// cierra al salir, y si la trampa redirige a su número, se apartan. Devuelve lo de
		// trap_run_debug
		static int pipeline_debug_trap(const t_node *command, int *input, int output[2]) {
			t_fd_guard guards[3];

			bash_command_set(node_text(command));
			fd_guard_push(&guards[0], input);
			fd_guard_push(&guards[1], &output[0]);
			fd_guard_push(&guards[2], &output[1]);
			int skip = trap_run_debug();
			fd_guard_pop(&guards[2]);
			fd_guard_pop(&guards[1]);
			fd_guard_pop(&guards[0]);
			return (skip);
		}

		// Crea un hijo por comando, unidos por tuberías, todos en el mismo trabajo. Devuelve
		// cuántos ha creado: si falla un pipe o un fork, los que ya corren se esperan igual. La
		// trampa DEBUG va antes de cada comando simple, en el shell, como en bash. Si extdebug
		// salta el comando, su hijo termina con 0 sin hacer nada (bash no lo crea, y si es el
		// último avisa de que no lo encuentra al esperarlo); si la trampa para la orden, no se
		// crean más
		// Con last, el último comando no se crea: se devuelve en *input la tubería de la que lee
		static int pipeline_start(const t_node *node, t_job *job, int async, int *last_input) {
			int job_control = job_control_active();
			int input = -1;
			int started = 0;

			for (const t_pipe_item *item = node->pipeline.commands; item; item = item->next) {
				if (last_input && !item->next) {
					*last_input = input;
					return (started);
				}
				int output[2] = { -1, -1 };
				if (item->next && pipe_open(output)) break;
				int skip = 0;
				if (item->command->type == NODE_SIMPLE) skip = pipeline_debug_trap(item->command, &input, output);
				if (executor_stopped()) {
					if (output[0] >= 0) close(output[0]);
					if (output[1] >= 0) close(output[1]);
					break;
				}

				pid_t pid = job_spawn(job);
				if (pid == 0) {
					if (skip) {
						if (input >= 0) close(input);
						if (output[0] >= 0) close(output[0]);
						if (output[1] >= 0) close(output[1]);
						child_exit(0);
					}
					if (async) background_child(job_control, input < 0);
					pipeline_child(item, input, output);
				}

				if (input >= 0) close(input);
				if (output[1] >= 0) close(output[1]);
				input = output[0];
				if (pid < 0) break;

				job_add_process(job, pid, node_text(item->command));
				started++;
			}

			if (input >= 0) close(input);
			return (started);
		}

	#pragma endregion

	#pragma region "Lastpipe"

		// Con lastpipe y sin control de trabajos, como bash: el último comando de un pipeline en
		// primer plano se ejecuta en el propio shell, leyendo de la tubería, así que lo que asigna
		// se queda (echo a | read x deja x). Devuelve su código
		static int pipeline_last_in_shell(const t_pipe_item *last, int input) {
			t_redirections undo;

			redirect_begin(&undo, 0);
			if (redirect_save(&undo, STDIN_FILENO)) {
				redirect_restore(&undo);
				close(input);
				return (1);
			}
			dup2(input, STDIN_FILENO);
			close(input);

			// La trampa DEBUG de un comando simple la ejecuta execute_simple
			execute(last->command);
			int exit_code = shell.exit_code;
			redirect_restore(&undo);
			return (exit_code);
		}

		// El código del pipeline: el del último comando, o con pipefail el del último que falla
		static int pipeline_code(const int *codes, int count) {
			int code = codes[count - 1];

			if (!shell.options.pipefail) return (code);
			for (int i = 0; i < count; ++i)
				if (codes[i]) code = codes[i];
			return (code);
		}

	#pragma endregion

	// a | b |& c: todos los comandos en hijos, también el último, salvo con lastpipe. En
	// primer plano deja PIPESTATUS y devuelve el código; en segundo plano, 0
	int pipeline_run(const t_node *node, int async) {
		int count = 0;
		for (const t_pipe_item *item = node->pipeline.commands; item; item = item->next) count++;

		int			lastpipe = (!async && count > 1 && shell.options.lastpipe && !job_control_active());
		int			last_input = -1;
		int			children = count - lastpipe;
		const t_pipe_item *last = node->pipeline.commands;
		while (last->next) last = last->next;

		t_job *job = job_start(!async);
		if (!job) return (1);

		// Si falla un pipe o un fork, el error ya ha cortado la orden: los que han empezado se
		// terminan, como terminate_current_pipeline de bash, y el código es el del error
		int *wanted_input = NULL;
		if (lastpipe) wanted_input = &last_input;
		int started = pipeline_start(node, job, async, wanted_input);
		if (started < children) {
			if (last_input >= 0) close(last_input);
			if (started) job_kill(job, SIGTERM);
			job_abandon(job);
			return (shell.exit_code);
		}
		if (async) {
			job_background(job);
			return (0);
		}

		int *codes = calloc(count, sizeof(int));
		int last_code = 0;
		if (lastpipe) last_code = pipeline_last_in_shell(last, last_input);
		int exit_code = job_wait(job, codes);
		if (!codes) return (exit_code);

		if (lastpipe) {
			codes[count - 1] = last_code;
			exit_code = pipeline_code(codes, count);
		}
		pipestatus_set(codes, count);
		free(codes);
		return (exit_code);
	}

#pragma endregion
