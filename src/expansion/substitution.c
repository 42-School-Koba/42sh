#pragma region "Includes"

	#include "expansion/expansion.h"
	#include "executor/executor.h"
	#include "internal/cleanup.h"
	#include "internal/descriptor.h"
	#include "internal/shell.h"
	#include "parser/lexer.h"
	#include "terminal/input.h"
	#include "terminal/terminal.h"
	#include "utils/utils.h"

	#include <errno.h>
	#include <fcntl.h>
	#include <signal.h>
	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>
	#include <unistd.h>

#pragma endregion

// Sustitución de comandos, $(...) y `...`, y de procesos, <(...) y >(...). Los hijos son
// trabajos internos (job_start_internal): como en bash, se quedan en el grupo de procesos del
// shell, no gastan número de trabajo, no salen en jobs y no se avisa si los mata una señal

#pragma region "Variables"

	#define PROCESS_FD_LIMIT	64		// /dev/fd/63, 62...: el libre más alto por debajo, como bash
	#define READ_SIZE			4096

	// Un descriptor de una sustitución de procesos, abierto hasta que termina la orden que lo creó
	typedef struct s_procsub {
		int					fd;
		struct s_procsub	*next;
	} t_procsub;

	static t_procsub	*g_procsubs;		// el más nuevo primero
	static int			g_open;				// cuántos hay abiertos
	static int			g_commands;			// sustituciones de comandos hechas, para el código de una orden sin comando

#pragma endregion

#pragma region "Child"

	// Lo común a los hijos de una sustitución: es un subshell, y set -e no se hereda salvo en modo
	// POSIX o con inherit_errexit, como en bash. Con control de trabajos en el padre, el hijo está
	// en su grupo y no debe detenerse con las teclas del terminal
	static void substitution_child(int job_control) {
		subshell_enter();
		shell.substitution = 1;
		lex_quiet_unterminated();
		if (!shell.options.posix && !shell.options.inherit_errexit) shell.options.errexit = 0;
		if (job_control) {
			signal(SIGTSTP, SIG_IGN);
			signal(SIGTTIN, SIG_IGN);
			signal(SIGTTOU, SIG_IGN);
		}
	}

	// Pone fd en target, cerrando el original
	static void move_to(int fd, int target) {
		if (fd == target) return;
		dup2(fd, target);
		close(fd);
	}

#pragma endregion

#pragma region "File"

	static void release_node(void *data) {
		t_node **node = data;

		node_free(*node);
		*node = NULL;
	}

	static void copy_file(int fd) {
		char	buffer[READ_SIZE];
		ssize_t	len;

		while ((len = read(fd, buffer, sizeof(buffer))) != 0) {
			if (len < 0 && errno == EINTR) continue;
			if (len < 0) break;
			for (ssize_t written = 0; written < len; ) {
				ssize_t done = write(STDOUT_FILENO, buffer + written, len - written);
				if (done < 0 && errno == EINTR) continue;
				if (done < 0) return;
				written += done;
			}
		}
	}

	// $(<fichero) y $(0<fichero): si es la única orden y su única redirección, el hijo copia el
	// fichero sin ejecutar nada, como bash. Devuelve 1 si lo era
	static int read_only_file(const char *text) {
		const char *start = text;

		while (*start == ' ' || *start == '\t' || *start == '\n') start++;
		if (*start == '0') start++;
		if (*start != '<' || start[1] == '<' || start[1] == '&' || start[1] == '>' || start[1] == '(') return (0);

		t_node *node = parse_only_command(text);
		if (!node) return (0);

		const t_redir *redir = node->redirs;
		if (node->type != NODE_SIMPLE || node->simple.words || node->simple.assigns || !redir || redir->next
			|| redir->type != REDIR_IN || redir->fd > 0 || redir->fd_variable) {
			node_free(node);
			return (0);
		}

		t_cleanup cleanup;
		cleanup_push(&cleanup, release_node, &node);
		int		ambiguous = 0;
		char	*path = expand_target(redir->target, &ambiguous);
		shell.exit_code = 1;
		if (path && ambiguous) error_print("%s: ambiguous redirect", redir->target->text);
		else if (path) {
			int fd = open(path, O_RDONLY);
			if (fd < 0) error_print("%s: %s", path, strerror(errno));
			else {
				copy_file(fd);
				close(fd);
				shell.exit_code = 0;
			}
		}
		free(path);
		cleanup_pop(&cleanup);
		node_free(node);
		return (1);
	}

#pragma endregion

#pragma region "Command"

	#pragma region "Child"

		// El hijo ejecuta el texto con la salida en la tubería y termina
		static void command_child(const char *text, int job_control) {
			substitution_child(job_control);
			if (!read_only_file(text)) run_string(text, SOURCE_SUBSTITUTION);
			child_exit(shell.exit_code);
		}

	#pragma endregion

	#pragma region "Read"

		static void release_text(void *data) {
			text_free(data);
		}

		// Todo lo que escribe el hijo, hasta que cierra la tubería
		static void read_all(int fd, t_text *content) {
			char	buffer[READ_SIZE];
			ssize_t	len;

			while ((len = read(fd, buffer, sizeof(buffer))) != 0) {
				if (len < 0 && errno == EINTR) {
					if (terminal.pending_hangup) shell_hangup();
					continue;
				}
				if (len < 0) break;
				text_append(content, buffer, (size_t)len);
			}
		}

		// Sin los NUL, que se avisan una vez como en bash 5.2, y sin los saltos de línea finales
		static char *output_text(t_text *content) {
			size_t kept = 0;

			for (size_t i = 0; i < content->len; ++i)
				if (content->value[i]) content->value[kept++] = content->value[i];
			if (kept != content->len) error_print("warning: command substitution: ignored null byte in input");
			while (kept && content->value[kept - 1] == '\n') kept--;
			content->len = kept;

			if (!content->value) return (ft_strdup(""));
			content->value[kept] = '\0';

			// Lo que sobra de la última vez que creció el texto se devuelve: con una salida de
			// cientos de megas puede ser casi la mitad
			char *output = text_take(content);
			char *trimmed = realloc(output, kept + 1);
			if (trimmed) output = trimmed;
			return (output);
		}

	#pragma endregion

	#pragma region "Substitute"

		// El texto de $(...) o de `...` (ya sin las barras de los backticks), ejecutado en un hijo.
		// $? queda con su código en cuanto termina, como en bash. Devuelve la salida, o NULL si
		// no se ha podido crear el hijo o si Ctrl+C lo ha cortado (expansion_status dice el código)
		char *command_substitute(const char *text) {
			int fds[2];

			// El fuzzing de las expansiones (tests/fuzz/expand.c) no ejecuta nada
			#ifdef SH42_FUZZ
				(void)text;
				(void)fds;
				return (ft_strdup(""));
			#endif

			// Sin pipe, como bash: avisa y la sustitución queda vacía, sin cambiar $?
			if (pipe(fds)) {
				error_print_system("cannot make pipe for command substitution: %s", strerror(errno));
				return (ft_strdup(""));
			}

			// El extremo del padre queda apartado, lejos de los del usuario y sin pasar a nadie
			t_fd_guard guard;
			fd_guard_push(&guard, &fds[0]);
			int		job_control = job_control_active();
			t_job	*job = job_start_internal(1);
			pid_t	pid = -1;
			if (job) pid = job_spawn(job);
			if (pid == 0) {
				fd_guard_pop(&guard);
				close(fds[0]);
				move_to(fds[1], STDOUT_FILENO);
				command_child(text, job_control);
			}

			// Si falla el fork, el error ya ha cortado la orden con su código
			close(fds[1]);
			if (pid < 0) {
				job_abandon(job);
				close(fds[0]);
				fd_guard_pop(&guard);
				if (job)	expansion_abort(shell.exit_code);
				else		expansion_discard();
				return (NULL);
			}
			job_add_process(job, pid, ft_strdup(text));

			t_text		content = {0};
			t_cleanup	cleanup;
			cleanup_push(&cleanup, release_text, &content);
			read_all(fds[0], &content);
			close(fds[0]);
			fd_guard_pop(&guard);

			shell.exit_code = job_wait(job, NULL);
			g_commands++;
			cleanup_pop(&cleanup);
			if (shell.interrupted || shell.exit) {
				text_free(&content);
				expansion_abort(shell.exit_code);
				return (NULL);
			}
			return (output_text(&content));
		}

		// Cuántas sustituciones de comandos se han hecho: una orden sin comando acaba con el
		// código de la última, si ha habido alguna
		int command_substitutions(void) {
			return (g_commands);
		}

	#pragma endregion

#pragma endregion

#pragma region "Process"

	#pragma region "Substitute"

		// <(...) y >(...): un hijo con la salida (o la entrada) en una tubería, y el otro extremo
		// en el shell, en el libre más alto por debajo del 64. Devuelve su ruta, /dev/fd/N, o NULL
		// si no se ha podido crear. $! es el PID del hijo, como en bash
		char *process_substitute(const char *text, int output) {
			int fds[2];

			#ifdef SH42_FUZZ
				(void)text;
				(void)output;
				(void)fds;
				return (ft_strdup("/dev/null"));
			#endif

			// Sin pipe, como bash: avisa y la sustitución queda vacía
			if (pipe(fds)) {
				error_print_system("cannot make pipe for process substitution: %s", strerror(errno));
				return (ft_strdup(""));
			}

			int		mine = fds[0];
			int		theirs = fds[1];
			int		target = STDOUT_FILENO;
			if (output) {
				mine = fds[1];
				theirs = fds[0];
				target = STDIN_FILENO;
			}

			t_procsub *procsub = calloc(1, sizeof(t_procsub));
			int		job_control = job_control_active();
			t_job	*job = NULL;
			pid_t	pid = -1;
			if (procsub) job = job_start_internal(0);
			if (job) pid = job_spawn(job);
			if (pid == 0) {
				free(procsub);
				close(mine);
				move_to(theirs, target);
				substitution_child(job_control);
				run_string(text, SOURCE_SUBSTITUTION);
				child_exit(shell.exit_code);
			}

			close(theirs);
			if (pid < 0) {
				if (!procsub) error_print("process substitution: %s", strerror(ENOMEM));
				job_abandon(job);
				free(procsub);
				close(mine);
				if (job)	expansion_abort(shell.exit_code);
				else		expansion_discard();
				return (NULL);
			}
			job_add_process(job, pid, ft_strdup(text));
			shell.last_background = pid;

			procsub->fd = fd_move_below(mine, PROCESS_FD_LIMIT);
			procsub->next = g_procsubs;
			g_procsubs = procsub;
			g_open++;

			char path[32];
			snprintf(path, sizeof(path), "/dev/fd/%d", procsub->fd);
			return (ft_strdup(path));
		}

	#pragma endregion

	#pragma region "Close"

		// Cuántas hay abiertas, para cerrar al terminar una orden las que haya creado ella
		int process_mark(void) {
			return (g_open);
		}

		// Cierra las abiertas después de mark: las de la orden que termina
		void process_close(int mark) {
			while (g_procsubs && g_open > mark) {
				t_procsub *next = g_procsubs->next;
				close(g_procsubs->fd);
				free(g_procsubs);
				g_procsubs = next;
				g_open--;
			}
		}

		// Al salir, o en un hijo que no las necesita
		void process_clear(void) {
			process_close(0);
		}

	#pragma endregion

#pragma endregion
