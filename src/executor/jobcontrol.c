#pragma region "Includes"

	#include "terminal/readinput/termcaps.h"
	#include "executor/executor.h"
	#include "executor/jobs.h"
	#include "terminal/terminal.h"
	#include "internal/descriptor.h"
	#include "internal/shell.h"

	#include <errno.h>
	#include <fcntl.h>
	#include <signal.h>
	#include <stdio.h>
	#include <string.h>
	#include <unistd.h>

#pragma endregion

#pragma region "Variables"

	// El terminal del shell, como el shell_tty de bash: una copia de stderr a partir del 10
	static int				g_tty = -1;
	static t_fd_guard		g_tty_guard;
	static pid_t			g_shell_pgid;
	static pid_t			g_original_pgid = -1;
	static struct termios	g_shell_tmodes;		// los del shell mientras un trabajo tiene el terminal

#pragma endregion

#pragma region "Set Group"

	// tcsetpgrp desde un grupo que no está en primer plano manda SIGTTOU, salvo que esté
	// ignorada o bloqueada: con una trampa en SIGTTOU no lo está. Como give_terminal_to de bash,
	// se bloquean las señales del terminal y SIGCHLD mientras dura
	static void terminal_set_group(int fd, pid_t pgid) {
		sigset_t blocked, previous;

		sigemptyset(&blocked);
		sigaddset(&blocked, SIGTTOU);
		sigaddset(&blocked, SIGTTIN);
		sigaddset(&blocked, SIGTSTP);
		sigaddset(&blocked, SIGCHLD);
		sigprocmask(SIG_BLOCK, &blocked, &previous);
		tcsetpgrp(fd, pgid);
		sigprocmask(SIG_SETMASK, &previous, NULL);
	}

#pragma endregion

#pragma region "Active"

	// set -m. Sin terminal, como en un script con set -m, los trabajos tienen su grupo pero el
	// terminal no se toca
	int job_control_active(void) {
		return (shell.options.monitor);
	}

	int job_control_terminal(void) {
		if (!shell.options.monitor) return (-1);
		return (g_tty);
	}

#pragma endregion

#pragma region "Initialize"

	// Como initialize_job_control de bash, en modo interactivo. Si el shell está en segundo
	// plano, se detiene hasta que lo traigan al primero. Después es líder de su grupo y tiene el
	// terminal. Sin terminal avisa como bash y sigue sin control de trabajos. El terminal es el
	// de control (/dev/tty), vaya adonde vaya la salida de errores; si no hay, la salida de errores
	void job_control_initialize(void) {
		int fd = open("/dev/tty", O_RDWR | O_CLOEXEC);
		if (fd >= 0 && fd < FD_INTERNAL_MIN) {
			int moved = fcntl(fd, F_DUPFD_CLOEXEC, FD_INTERNAL_MIN);
			close(fd);
			fd = moved;
		}
		if (fd < 0) fd = fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, FD_INTERNAL_MIN);

		if (fd >= 0) fd = fd_move_high(fd);
		pid_t terminal_pgid = -1;
		while (fd >= 0) {
			terminal_pgid = tcgetpgrp(fd);
			if (terminal_pgid == -1 || terminal_pgid == getpgrp()) break;
			kill(-getpgrp(), SIGTTIN);
		}

		if (terminal_pgid == -1) {
			int error = errno;
			if (fd >= 0) close(fd);
			dprintf(STDERR_FILENO, "%s: cannot set terminal process group (%ld): %s\n", shell.name, (long)getpgrp(), strerror(error));
			dprintf(STDERR_FILENO, "%s: no job control in this shell\n", shell.name);
			shell.options.monitor = 0;
			return;
		}

		// SIGTSTP, SIGTTIN y SIGTTOU quedan ignoradas antes de tocar el terminal: si no, el
		// shell se detendría al recuperarlo desde otro grupo
		g_tty = fd;
		fd_guard_push(&g_tty_guard, &g_tty);
		g_original_pgid = getpgrp();
		shell.options.monitor = 1;
		signals_set();
		if (getpid() != getpgrp()) setpgid(0, 0);
		g_shell_pgid = getpgrp();
		terminal_set_group(g_tty, g_shell_pgid);

		// Como el get_tty_state del arranque en bash: con checkwinsize, LINES y COLUMNS
		if (shell.options.checkwinsize) terminal_size_check(g_tty);
	}

#pragma endregion

#pragma region "Terminal"

	// Antes de dar el terminal se guardan los modos del shell, para recuperarlos si el trabajo
	// se detiene o muere por una señal. Uno que se detuvo recupera los suyos
	void job_control_give_terminal(pid_t pgid, const struct termios *modes) {
		if (g_tty < 0 || !shell.options.monitor) return;

		tcgetattr(g_tty, &g_shell_tmodes);
		if (modes) tcsetattr(g_tty, TCSADRAIN, modes);
		terminal_set_group(g_tty, pgid);
	}

	void job_control_take_terminal(int restore_modes) {
		if (g_tty < 0 || !shell.options.monitor) return;

		terminal_set_group(g_tty, g_shell_pgid);
		if (restore_modes) tcsetattr(g_tty, TCSADRAIN, &g_shell_tmodes);
	}

#pragma endregion

#pragma region "Child"

	// En el hijo, antes de devolver las señales a su acción por defecto: entra en el grupo del
	// trabajo y, si va en primer plano, toma el terminal (con SIGTTOU bloqueada). Un subshell
	// no tiene control de trabajos: sus hijos se quedan en su grupo
	void job_control_child(t_job *job) {
		if (job && shell.options.monitor) {
			pid_t pgid = job->pgid;
			if (!pgid) pgid = getpid();
			setpgid(0, pgid);
			if (job->foreground && g_tty >= 0) terminal_set_group(g_tty, pgid);
		}
		shell.options.monitor = 0;
	}

#pragma endregion

#pragma region "End"

	// Al salir el shell principal: los trabajos detenidos reciben SIGTERM y SIGCONT, con
	// huponexit en un shell de login todos reciben SIGHUP, y el terminal vuelve al grupo que
	// lo tenía al arrancar, como end_job_control de bash
	void job_control_end(void) {
		if (shell.is_child) return;

		if (shell.mode == MD_INTERACTIVE && shell.login_shell && shell.options.huponexit) jobs_hangup(1);
		if (shell.options.monitor) jobs_terminate_stopped();
		if (g_tty >= 0 && g_original_pgid > 0 && g_original_pgid != g_shell_pgid) {
			setpgid(0, g_original_pgid);
			terminal_set_group(g_tty, g_original_pgid);
		}
	}

#pragma endregion
