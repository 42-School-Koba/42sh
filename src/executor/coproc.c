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

#pragma region "Variables"

	// Como bash, un solo coproceso a la vez: uno nuevo avisa y olvida el anterior
	#define COPROC_FD_LIMIT		64

	typedef struct s_coproc {
		char	*name;
		pid_t	pid;
		int		read_fd;			// lo que escribe el coproceso
		int		write_fd;			// su entrada
	} t_coproc;

	static t_coproc g_coproc = {NULL, 0, -1, -1};

#pragma endregion

#pragma region "Descriptors"

	// Al número libre más alto por debajo del 64, como move_to_high_fd de bash: así los dos
	// extremos quedan en el 63 y el 60 y no chocan con los que pide el usuario
	static int move_below_64(int fd) {
		for (int candidate = COPROC_FD_LIMIT - 1; candidate > fd; --candidate) {
			if (fcntl(candidate, F_GETFD) != -1 || errno != EBADF) continue;
			int moved = fcntl(fd, F_DUPFD, candidate);
			if (moved < 0) return (fd);
			close(fd);
			return (moved);
		}
		return (fd);
	}

	static int coproc_pipe(int fds[2]) {
		if (pipe(fds)) {
			error_print("pipe error: %s", strerror(errno));
			return (1);
		}
		fds[0] = move_below_64(fds[0]);
		fds[1] = move_below_64(fds[1]);
		return (0);
	}

	static void close_pair(int fds[2]) {
		close(fds[0]);
		close(fds[1]);
	}

#pragma endregion

#pragma region "Variables"

	// NOMBRE=(lectura escritura) y NOMBRE_PID
	static void coproc_set_variables(void) {
		char number[32];

		variable_unset(shell.env, g_coproc.name, 0);
		snprintf(number, sizeof(number), "%d", g_coproc.read_fd);
		variable_array_set(shell.env, g_coproc.name, 0, number, 0, 0);
		snprintf(number, sizeof(number), "%d", g_coproc.write_fd);
		variable_array_set(shell.env, g_coproc.name, 1, number, 0, 0);

		char *pid_name = ft_strjoin(g_coproc.name, "_PID", J_FREE_NONE);
		snprintf(number, sizeof(number), "%d", (int)g_coproc.pid);
		if (pid_name) variable_scalar_set(shell.env, pid_name, number, 0, VAR_NONE, 0);
		free(pid_name);
	}

	static void coproc_forget(void) {
		free(g_coproc.name);
		g_coproc.name = NULL;
		g_coproc.pid = 0;
		g_coproc.read_fd = -1;
		g_coproc.write_fd = -1;
	}

	// Cuando se recoge el coproceso: se cierran sus descriptores y desaparecen sus variables
	void coproc_reaped(pid_t pid) {
		if (!g_coproc.name || g_coproc.pid != pid) return;

		if (g_coproc.read_fd >= 0)	close(g_coproc.read_fd);
		if (g_coproc.write_fd >= 0)	close(g_coproc.write_fd);
		variable_unset(shell.env, g_coproc.name, 0);
		char *pid_name = ft_strjoin(g_coproc.name, "_PID", J_FREE_NONE);
		if (pid_name) variable_unset(shell.env, pid_name, 0);
		free(pid_name);
		coproc_forget();
	}

	// Un hijo no tiene coproceso propio; los descriptores, si los hereda, se cierran al salir
	void coproc_clear(void) {
		coproc_forget();
	}

#pragma endregion

#pragma region "Execute"

	#pragma region "Child"

		// La entrada y la salida del coproceso son las tuberías. Va en segundo plano: sin control
		// de trabajos ignora SIGINT y SIGQUIT, como un &
		static void coproc_child(const t_node *node, int to_child[2], int from_child[2]) {
			close(to_child[1]);
			close(from_child[0]);
			if (dup2(to_child[0], STDIN_FILENO) < 0 || dup2(from_child[1], STDOUT_FILENO) < 0) child_exit(1);
			if (to_child[0] != STDIN_FILENO)		close(to_child[0]);
			if (from_child[1] != STDOUT_FILENO)	close(from_child[1]);
			if (!job_control_active()) {
				signal(SIGINT, SIG_IGN);
				signal(SIGQUIT, SIG_IGN);
			}
			coproc_clear();
			execute_in_child(node->coproc.body, 1);
		}

	#pragma endregion

	// coproc [NOMBRE] orden: la orden en segundo plano con dos tuberías, una para escribirle y
	// otra para leer lo que escribe, en NOMBRE[1] y NOMBRE[0] (COPROC sin nombre)
	void execute_coproc(const t_node *node) {
		const char *name = (node->coproc.name) ? node->coproc.name : "COPROC";

		if (variable_validate(name)) {
			error_print("`%s': not a valid identifier", name);
			shell.exit_code = 1;
			return;
		}
		if (g_coproc.name && g_coproc.pid > 0) {
			error_print("warning: execute_coproc: coproc [%d:%s] still exists", (int)g_coproc.pid, g_coproc.name);
			coproc_forget();
		}

		int from_child[2];
		int to_child[2];
		if (coproc_pipe(from_child)) {
			shell.exit_code = 1;
			return;
		}
		if (coproc_pipe(to_child)) {
			close_pair(from_child);
			shell.exit_code = 1;
			return;
		}

		t_job *job = job_start(0);
		pid_t pid = (job) ? job_spawn(job) : -1;
		if (pid < 0) {
			if (job) job_abandon(job);
			close_pair(from_child);
			close_pair(to_child);
			shell.exit_code = 1;
			return;
		}
		if (pid == 0) coproc_child(node, to_child, from_child);

		close(from_child[1]);
		close(to_child[0]);
		fcntl(from_child[0], F_SETFD, FD_CLOEXEC);
		fcntl(to_child[1], F_SETFD, FD_CLOEXEC);
		fd_mark_user(from_child[0]);
		fd_mark_user(to_child[1]);

		g_coproc.name = ft_strdup(name);
		g_coproc.pid = pid;
		g_coproc.read_fd = from_child[0];
		g_coproc.write_fd = to_child[1];
		if (g_coproc.name) coproc_set_variables();

		job_add_process(job, pid, node_text(node));
		job_background(job);
		shell.exit_code = 0;
	}

#pragma endregion
