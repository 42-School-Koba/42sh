#pragma region "Includes"

	#include "executor/jobs.h"
	#include "internal/trap.h"
	#include "parser/lexer.h"

	#include "terminal/terminal.h"
	#include "terminal/readinput/readinput.h"
	#include "terminal/readinput/termcaps.h"
	#include "internal/shell.h"
	#include "internal/descriptor.h"
	#include "utils/utils.h"
	#include <errno.h>
	#include <fcntl.h>
	#include <signal.h>
	#include <stdio.h>
	#include <string.h>
	#include <unistd.h>

#pragma endregion

#pragma region "Description"

	// El texto de strsignal ("Segmentation fault", "Real-time signal 3"). Para las de tiempo real
	// y las desconocidas, glibc lo construye con asprintf en un búfer que se queda reservado hasta
	// el final: un proceso que sale después lo deja alcanzable. Esos se escriben aquí, igual
	const char *signal_description(int sig) {
		static char	buffer[64];

		if (sig >= SIGRTMIN && sig <= SIGRTMAX) {
			snprintf(buffer, sizeof(buffer), "Real-time signal %d", sig - SIGRTMIN);
			return (buffer);
		}
		if (sig <= 0 || sig >= NSIG) {
			snprintf(buffer, sizeof(buffer), "Unknown signal %d", sig);
			return (buffer);
		}

		return (strsignal(sig));
	}

#pragma endregion

#pragma region "Signal to STR"

	const char *signal_to_str(int sig) {
		switch (sig) {
			case 0:			return ("EXIT");
			case SIGHUP:	return ("SIGHUP");
			case SIGINT:	return ("SIGINT");
			case SIGQUIT:	return ("SIGQUIT");
			case SIGILL:	return ("SIGILL");
			case SIGTRAP:	return ("SIGTRAP");
			case SIGABRT:	return ("SIGABRT");
			case SIGBUS:	return ("SIGBUS");
			case SIGFPE:	return ("SIGFPE");
			case SIGKILL:	return ("SIGKILL");
			case SIGUSR1:	return ("SIGUSR1");
			case SIGSEGV:	return ("SIGSEGV");
			case SIGUSR2:	return ("SIGUSR2");
			case SIGPIPE:	return ("SIGPIPE");
			case SIGALRM:	return ("SIGALRM");
			case SIGTERM:	return ("SIGTERM");
			case SIGCHLD:	return ("SIGCHLD");
			case SIGSTKFLT:	return ("SIGSTKFLT");
			case SIGCONT:	return ("SIGCONT");
			case SIGSTOP:	return ("SIGSTOP");
			case SIGTSTP:	return ("SIGTSTP");
			case SIGTTIN:	return ("SIGTTIN");
			case SIGTTOU:	return ("SIGTTOU");
			case SIGURG:	return ("SIGURG");
			case SIGXCPU:	return ("SIGXCPU");
			case SIGXFSZ:	return ("SIGXFSZ");
			case SIGVTALRM:	return ("SIGVTALRM");
			case SIGPROF:	return ("SIGPROF");
			case SIGWINCH:	return ("SIGWINCH");
			case SIGIO:		return ("SIGIO");
			case SIGPWR:	return ("SIGPWR");
			case SIGSYS:	return ("SIGSYS");
		}

		if (sig == SIGRTMIN)	return ("SIGRTMIN");
		if (sig == SIGRTMIN+1)	return ("SIGRTMIN+1");
		if (sig == SIGRTMIN+2)	return ("SIGRTMIN+2");
		if (sig == SIGRTMIN+3)	return ("SIGRTMIN+3");
		if (sig == SIGRTMIN+4)	return ("SIGRTMIN+4");
		if (sig == SIGRTMIN+5)	return ("SIGRTMIN+5");
		if (sig == SIGRTMIN+6)	return ("SIGRTMIN+6");
		if (sig == SIGRTMIN+7)	return ("SIGRTMIN+7");
		if (sig == SIGRTMIN+8)	return ("SIGRTMIN+8");
		if (sig == SIGRTMIN+9)	return ("SIGRTMIN+9");
		if (sig == SIGRTMIN+10)	return ("SIGRTMIN+10");
		if (sig == SIGRTMIN+11)	return ("SIGRTMIN+11");
		if (sig == SIGRTMIN+12)	return ("SIGRTMIN+12");
		if (sig == SIGRTMIN+13)	return ("SIGRTMIN+13");
		if (sig == SIGRTMIN+14)	return ("SIGRTMIN+14");
		if (sig == SIGRTMIN+15)	return ("SIGRTMIN+15");

		if (sig == SIGRTMAX-14)	return ("SIGRTMAX-14");
		if (sig == SIGRTMAX-13)	return ("SIGRTMAX-13");
		if (sig == SIGRTMAX-12)	return ("SIGRTMAX-12");
		if (sig == SIGRTMAX-11)	return ("SIGRTMAX-11");
		if (sig == SIGRTMAX-10)	return ("SIGRTMAX-10");
		if (sig == SIGRTMAX-9)	return ("SIGRTMAX-9");
		if (sig == SIGRTMAX-8)	return ("SIGRTMAX-8");
		if (sig == SIGRTMAX-7)	return ("SIGRTMAX-7");
		if (sig == SIGRTMAX-6)	return ("SIGRTMAX-6");
		if (sig == SIGRTMAX-5)	return ("SIGRTMAX-5");
		if (sig == SIGRTMAX-4)	return ("SIGRTMAX-4");
		if (sig == SIGRTMAX-3)	return ("SIGRTMAX-3");
		if (sig == SIGRTMAX-2)	return ("SIGRTMAX-2");
		if (sig == SIGRTMAX-1)	return ("SIGRTMAX-1");
		if (sig == SIGRTMAX)	return ("SIGRTMAX");

		return (NULL);
	}

#pragma endregion

#pragma region "STR to Signal"

	int str_to_signal(const char *sig) {
		if (!sig) return (-1);

		char *signal = ft_strdup(sig);
		if (!signal) return (-1);
		signal = ft_toupper_s(signal);

		if (!strcmp(signal, "EXIT"))										return (free(signal), 0);
		if (!strcmp(signal, "HUP")		||	!strcmp(signal, "SIGHUP"))		return (free(signal), SIGHUP);
		if (!strcmp(signal, "INT")		||	!strcmp(signal, "SIGINT"))		return (free(signal), SIGINT);
		if (!strcmp(signal, "QUIT")		||	!strcmp(signal, "SIGQUIT"))		return (free(signal), SIGQUIT);
		if (!strcmp(signal, "ILL")		||	!strcmp(signal, "SIGILL"))		return (free(signal), SIGILL);
		if (!strcmp(signal, "TRAP")		||	!strcmp(signal, "SIGTRAP"))		return (free(signal), SIGTRAP);
		if (!strcmp(signal, "ABRT")		||	!strcmp(signal, "SIGABRT"))		return (free(signal), SIGABRT);
		if (!strcmp(signal, "BUS")		||	!strcmp(signal, "SIGBUS"))		return (free(signal), SIGBUS);
		if (!strcmp(signal, "FPE")		||	!strcmp(signal, "SIGFPE"))		return (free(signal), SIGFPE);
		if (!strcmp(signal, "KILL")		||	!strcmp(signal, "SIGKILL"))		return (free(signal), SIGKILL);
		if (!strcmp(signal, "USR1")		||	!strcmp(signal, "SIGUSR1"))		return (free(signal), SIGUSR1);
		if (!strcmp(signal, "SEGV")		||	!strcmp(signal, "SIGSEGV"))		return (free(signal), SIGSEGV);
		if (!strcmp(signal, "USR2")		||	!strcmp(signal, "SIGUSR2"))		return (free(signal), SIGUSR2);
		if (!strcmp(signal, "PIPE")		||	!strcmp(signal, "SIGPIPE"))		return (free(signal), SIGPIPE);
		if (!strcmp(signal, "ALRM")		||	!strcmp(signal, "SIGALRM"))		return (free(signal), SIGALRM);
		if (!strcmp(signal, "TERM")		||	!strcmp(signal, "SIGTERM"))		return (free(signal), SIGTERM);
		if (!strcmp(signal, "STKFLT")	||	!strcmp(signal, "SIGSTKFLT"))	return (free(signal), SIGSTKFLT);
		if (!strcmp(signal, "CHLD")		||	!strcmp(signal, "SIGCHLD"))		return (free(signal), SIGCHLD);
		if (!strcmp(signal, "CONT")		||	!strcmp(signal, "SIGCONT"))		return (free(signal), SIGCONT);
		if (!strcmp(signal, "STOP")		||	!strcmp(signal, "SIGSTOP"))		return (free(signal), SIGSTOP);
		if (!strcmp(signal, "TSTP")		||	!strcmp(signal, "SIGTSTP"))		return (free(signal), SIGTSTP);
		if (!strcmp(signal, "TTIN")		||	!strcmp(signal, "SIGTTIN"))		return (free(signal), SIGTTIN);
		if (!strcmp(signal, "TTOU")		||	!strcmp(signal, "SIGTTOU"))		return (free(signal), SIGTTOU);
		if (!strcmp(signal, "URG")		||	!strcmp(signal, "SIGURG"))		return (free(signal), SIGURG);
		if (!strcmp(signal, "XCPU")		||	!strcmp(signal, "SIGXCPU"))		return (free(signal), SIGXCPU);
		if (!strcmp(signal, "XFSZ")		||	!strcmp(signal, "SIGXFSZ"))		return (free(signal), SIGXFSZ);
		if (!strcmp(signal, "VTALRM")	||	!strcmp(signal, "SIGVTALRM"))	return (free(signal), SIGVTALRM);
		if (!strcmp(signal, "PROF")		||	!strcmp(signal, "SIGPROF"))		return (free(signal), SIGPROF);
		if (!strcmp(signal, "WINCH")	||	!strcmp(signal, "SIGWINCH"))	return (free(signal), SIGWINCH);
		if (!strcmp(signal, "IO")		||	!strcmp(signal, "SIGIO"))		return (free(signal), SIGIO);
		if (!strcmp(signal, "PWR")		||	!strcmp(signal, "SIGPWR"))		return (free(signal), SIGPWR);
		if (!strcmp(signal, "SYS")		||	!strcmp(signal, "SIGSYS"))		return (free(signal), SIGSYS);

		if (!strcmp(signal, "RTMIN")	||	!strcmp(signal, "SIGRTMIN"))	return (free(signal), SIGRTMIN);
		if (!strcmp(signal, "RTMIN+1")	||	!strcmp(signal, "SIGRTMIN+1"))	return (free(signal), SIGRTMIN+1);
		if (!strcmp(signal, "RTMIN+2")	||	!strcmp(signal, "SIGRTMIN+2"))	return (free(signal), SIGRTMIN+2);
		if (!strcmp(signal, "RTMIN+3")	||	!strcmp(signal, "SIGRTMIN+3"))	return (free(signal), SIGRTMIN+3);
		if (!strcmp(signal, "RTMIN+4")	||	!strcmp(signal, "SIGRTMIN+4"))	return (free(signal), SIGRTMIN+4);
		if (!strcmp(signal, "RTMIN+5")	||	!strcmp(signal, "SIGRTMIN+5"))	return (free(signal), SIGRTMIN+5);
		if (!strcmp(signal, "RTMIN+6")	||	!strcmp(signal, "SIGRTMIN+6"))	return (free(signal), SIGRTMIN+6);
		if (!strcmp(signal, "RTMIN+7")	||	!strcmp(signal, "SIGRTMIN+7"))	return (free(signal), SIGRTMIN+7);
		if (!strcmp(signal, "RTMIN+8")	||	!strcmp(signal, "SIGRTMIN+8"))	return (free(signal), SIGRTMIN+8);
		if (!strcmp(signal, "RTMIN+9")	||	!strcmp(signal, "SIGRTMIN+9"))	return (free(signal), SIGRTMIN+9);
		if (!strcmp(signal, "RTMIN+10")	||	!strcmp(signal, "SIGRTMIN+10"))	return (free(signal), SIGRTMIN+10);
		if (!strcmp(signal, "RTMIN+11")	||	!strcmp(signal, "SIGRTMIN+11"))	return (free(signal), SIGRTMIN+11);
		if (!strcmp(signal, "RTMIN+12")	||	!strcmp(signal, "SIGRTMIN+12"))	return (free(signal), SIGRTMIN+12);
		if (!strcmp(signal, "RTMIN+13")	||	!strcmp(signal, "SIGRTMIN+13"))	return (free(signal), SIGRTMIN+13);
		if (!strcmp(signal, "RTMIN+14")	||	!strcmp(signal, "SIGRTMIN+14"))	return (free(signal), SIGRTMIN+14);
		if (!strcmp(signal, "RTMIN+15")	||	!strcmp(signal, "SIGRTMIN+15"))	return (free(signal), SIGRTMIN+15);

		if (!strcmp(signal, "RTMAX-14")	||	!strcmp(signal, "SIGRTMAX-14"))	return (free(signal), SIGRTMAX-14);
		if (!strcmp(signal, "RTMAX-13")	||	!strcmp(signal, "SIGRTMAX-13"))	return (free(signal), SIGRTMAX-13);
		if (!strcmp(signal, "RTMAX-12")	||	!strcmp(signal, "SIGRTMAX-12"))	return (free(signal), SIGRTMAX-12);
		if (!strcmp(signal, "RTMAX-11")	||	!strcmp(signal, "SIGRTMAX-11"))	return (free(signal), SIGRTMAX-11);
		if (!strcmp(signal, "RTMAX-10")	||	!strcmp(signal, "SIGRTMAX-10"))	return (free(signal), SIGRTMAX-10);
		if (!strcmp(signal, "RTMAX-9")	||	!strcmp(signal, "SIGRTMAX-9"))	return (free(signal), SIGRTMAX-9);
		if (!strcmp(signal, "RTMAX-8")	||	!strcmp(signal, "SIGRTMAX-8"))	return (free(signal), SIGRTMAX-8);
		if (!strcmp(signal, "RTMAX-7")	||	!strcmp(signal, "SIGRTMAX-7"))	return (free(signal), SIGRTMAX-7);
		if (!strcmp(signal, "RTMAX-6")	||	!strcmp(signal, "SIGRTMAX-6"))	return (free(signal), SIGRTMAX-6);
		if (!strcmp(signal, "RTMAX-5")	||	!strcmp(signal, "SIGRTMAX-5"))	return (free(signal), SIGRTMAX-5);
		if (!strcmp(signal, "RTMAX-4")	||	!strcmp(signal, "SIGRTMAX-4"))	return (free(signal), SIGRTMAX-4);
		if (!strcmp(signal, "RTMAX-3")	||	!strcmp(signal, "SIGRTMAX-3"))	return (free(signal), SIGRTMAX-3);
		if (!strcmp(signal, "RTMAX-2")	||	!strcmp(signal, "SIGRTMAX-2"))	return (free(signal), SIGRTMAX-2);
		if (!strcmp(signal, "RTMAX-1")	||	!strcmp(signal, "SIGRTMAX-1"))	return (free(signal), SIGRTMAX-1);
		if (!strcmp(signal, "RTMAX")	||	!strcmp(signal, "SIGRTMAX"))	return (free(signal), SIGRTMAX);

		return (free(signal), -1);
	}

#pragma endregion

#pragma region "List"

	// kill -l y trap -l: cinco por línea, separadas por tabuladores, como bash
	void signal_list(int fd) {
		t_text	out = {0};
		int		column = 0;
		char	buffer[64];

		for (int sig = 1; sig < NSIG; ++sig) {
			const char *name = signal_to_str(sig);
			if (!name) continue;
			snprintf(buffer, sizeof(buffer), "%2d) %s", sig, name);
			text_append(&out, buffer, strlen(buffer));
			if (++column % 5 == 0)	text_append_char(&out, '\n');
			else					text_append_char(&out, '\t');
		}
		if (column % 5) text_append_char(&out, '\n');

		size_t	len = out.len;
		char	*list = text_take(&out);
		if (list) write(fd, list, len);
		free(list);
	}

#pragma endregion

#pragma region "Handlers"

	// Ctrl+C llega al editor como el byte 3, porque el modo crudo quita ISIG. Esto es un SIGINT
	// enviado desde fuera, o el de un shell no interactivo, que se atiende entre órdenes
	#pragma region "Wake Pipe"

		// La espera del editor no puede bloquear las señales hasta el último momento con la máscara
		// de pselect: valgrind 3.22 da un falso error si una señal reinicia la llamada, y solo se
		// bloqueaban SIGINT y SIGWINCH. Cada manejador deja un byte en esta tubería, y el editor
		// espera al terminal y a ella: una señal que llega justo antes de esperar la despierta igual
		static int			g_wake[2] = { -1, -1 };
		static pid_t		g_wake_owner;
		static t_fd_guard	g_wake_guards[2];

		// Desde un manejador: solo write, y errno intacto. Llena, no bloquea y no importa
		void signal_wake(void) {
			int saved_errno = errno;

			if (g_wake[1] >= 0) {
				ssize_t written = write(g_wake[1], "", 1);
				(void) written;
			}
			errno = saved_errno;
		}

		static void wake_close(void) {
			for (int i = 0; i < 2; ++i) {
				if (g_wake[i] < 0) continue;
				fd_guard_pop(&g_wake_guards[i]);
				close(g_wake[i]);
				g_wake[i] = -1;
			}
		}

		// El extremo de lectura, creado la primera vez que espera cada proceso: un hijo no comparte
		// la del padre. -1 si no se puede crear, y entonces solo despierta la propia señal
		int signal_wake_fd(void) {
			if (g_wake[0] >= 0 && g_wake_owner == getpid()) return (g_wake[0]);
			wake_close();

			int fds[2];
			if (pipe(fds)) return (-1);
			for (int i = 0; i < 2; ++i) {
				fcntl(fds[i], F_SETFL, fcntl(fds[i], F_GETFL) | O_NONBLOCK);
				fds[i] = fd_move_high(fds[i]);
			}
			// El de lectura primero: un manejador solo escribe cuando ya hay dónde leer
			g_wake[0] = fds[0];
			fd_guard_push(&g_wake_guards[0], &g_wake[0]);
			g_wake[1] = fds[1];
			fd_guard_push(&g_wake_guards[1], &g_wake[1]);
			g_wake_owner = getpid();
			return (g_wake[0]);
		}

		// Antes de mirar las marcas: lo que llegue después deja otro byte
		void signal_wake_drain(void) {
			char buffer[64];

			if (g_wake[0] < 0 || g_wake_owner != getpid()) return;
			while (read(g_wake[0], buffer, sizeof(buffer)) > 0) {}
		}

	#pragma endregion

	static void sigint_handler(int sig) {
		terminal.signal = sig;
		terminal.pending_interrupt = 1;
		signal_wake();
	}

	// El editor lee el tamaño nuevo y repinta la línea cuando atiende la marca
	static void sigwinch_handler(int sig) {
		(void) sig;
		terminal.pending_resize = 1;
		signal_wake();
	}

	// El terminal se ha cerrado: el shell interactivo avisa a sus trabajos y termina, entre
	// órdenes o en cuanto deja de esperar una tecla
	static void sighup_handler(int sig) {
		(void) sig;
		terminal.pending_hangup = 1;
		terminal.input_closed = 1;
		signal_wake();
	}

	// Un hijo ha cambiado de estado. Con set -b, el editor avisa sin esperar al siguiente prompt
	static void sigchld_handler(int sig) {
		(void) sig;
		if (!shell.options.notify) return;
		terminal.pending_child = 1;
		signal_wake();
	}

#pragma endregion

#pragma region "Install"

	#pragma region "Ignored At Start"

		// Las señales que el shell recibió ya ignoradas. En un shell no interactivo siguen
		// ignoradas, también en sus hijos, y no se pueden atrapar, como en POSIX
		static int	g_ignored_at_start[NSIG];
		static int	g_ignored_checked;

		static void check_ignored(void) {
			struct sigaction action;

			if (g_ignored_checked) return;
			g_ignored_checked = 1;
			for (int sig = 1; sig < NSIG; ++sig) {
				if (!sigaction(sig, NULL, &action) && action.sa_handler == SIG_IGN) g_ignored_at_start[sig] = 1;
			}
		}

		int signal_ignored_at_start(int sig) {
			check_ignored();
			if (sig <= 0 || sig >= NSIG) return (0);
			return (g_ignored_at_start[sig]);
		}

		// Sin control de trabajos, una lista en segundo plano ignora SIGINT y SIGQUIT, y como pide
		// POSIX sus comandos lo heredan, hasta que la lista cambie la trampa de la señal
		static int	g_async_ignored[NSIG];

		void signal_async_ignore(void) {
			g_async_ignored[SIGINT] = g_async_ignored[SIGQUIT] = 1;
			signal(SIGINT, SIG_IGN);
			signal(SIGQUIT, SIG_IGN);
		}

		void signal_async_forget(int sig) {
			if (sig > 0 && sig < NSIG) g_async_ignored[sig] = 0;
		}

		// En un hijo, una señal que tenía una trampa con orden vuelve a la acción por defecto, como
		// en bash, aunque el shell la recibiera ignorada: para el hijo deja de venir ignorada
		void signal_forget_ignored(int sig) {
			check_ignored();
			if (sig > 0 && sig < NSIG) g_ignored_at_start[sig] = 0;
		}

		// Una señal que llegó ignorada y no se puede atrapar ni restaurar, como el SIG_HARD_IGNORE
		// de bash: todas en el shell no interactivo, y en el interactivo solo SIGINT, SIGQUIT y
		// SIGTERM. Las demás, el shell interactivo las trata como si no vinieran ignoradas
		int signal_hard_ignored(int sig) {
			if (!signal_ignored_at_start(sig)) return (0);
			if (!shell.interactive) return (1);
			return (sig == SIGINT || sig == SIGQUIT || sig == SIGTERM);
		}

	#pragma endregion

	// Sin SA_RESTART, para que la espera de una tecla o de un hijo se corte al llegar la señal
	static void signal_handle(int sig, void (*handler)(int)) {
		struct sigaction action;

		memset(&action, 0, sizeof(action));
		action.sa_handler = handler;
		sigemptyset(&action.sa_mask);
		action.sa_flags = 0;
		sigaction(sig, &action, NULL);
	}

	// La acción del shell para una señal: la de su trampa si la tiene, y si no la del modo.
	// El modo interactivo ignora SIGQUIT y SIGTERM, y con control de trabajos SIGTSTP, SIGTTIN
	// y SIGTTOU, como bash. SIGINT siempre se atiende: un shell no interactivo la mira al
	// terminar cada orden
	void signal_install(int sig) {
		if (sig <= 0 || sig >= NSIG || sig == SIGKILL || sig == SIGSTOP) return;

		// Un subshell de un shell interactivo ya no tiene las acciones del modo interactivo: su
		// trap - TERM deja la acción por defecto, como en bash
		int			interactive = (shell.interactive && !shell.is_child);
		const char	*trap = trap_command(sig);

		// Las que quedan fijas se deciden con el shell principal: en un subshell de uno
		// interactivo, una que llegó ignorada y no es SIGINT, SIGQUIT ni SIGTERM se puede atrapar
		if (!interactive && signal_hard_ignored(sig))		return (signal_handle(sig, SIG_IGN));
		if (trap && !*trap)									return (signal_handle(sig, SIG_IGN));
		if (!trap && g_async_ignored[sig])					return (signal_handle(sig, SIG_IGN));
		if (trap)											return (signal_handle(sig, trap_handler));

		// SIGCHLD reinicia las llamadas: solo tiene que despertar la espera de una tecla
		if (sig == SIGCHLD && interactive) {
			struct sigaction action;
			memset(&action, 0, sizeof(action));
			action.sa_handler = sigchld_handler;
			sigemptyset(&action.sa_mask);
			action.sa_flags = SA_RESTART;
			sigaction(sig, &action, NULL);
			return;
		}

		void (*action)(int) = SIG_DFL;
		int job_control = (interactive && shell.options.monitor);

		if (sig == SIGINT)								action = sigint_handler;
		if (sig == SIGWINCH)							action = sigwinch_handler;
		if (sig == SIGHUP && interactive)				action = sighup_handler;
		// Un shell no interactivo no ignora SIGQUIT, como pide POSIX: bash sí (docs/manual/paginas/mejoras.md)
		if ((sig == SIGQUIT || sig == SIGTERM) && interactive)						action = SIG_IGN;
		if ((sig == SIGTSTP || sig == SIGTTIN || sig == SIGTTOU) && job_control)	action = SIG_IGN;
		signal_handle(sig, action);
	}

	void signals_set(void) {
		check_ignored();
		for (int sig = 1; sig < NSIG; ++sig) {
			// Las que llegaron ignoradas también: el shell interactivo les devuelve su acción por
			// defecto, como bash, y el no interactivo las deja ignoradas
			if (trap_command(sig) || sig == SIGINT || sig == SIGWINCH || sig == SIGHUP || sig == SIGQUIT || sig == SIGCHLD
				|| sig == SIGTERM || sig == SIGTSTP || sig == SIGTTIN || sig == SIGTTOU || g_ignored_at_start[sig])
				signal_install(sig);
		}
	}

	// Antes de un execve: todo vuelve a la acción por defecto, salvo las trampas que ignoran la
	// señal y lo que el shell recibió ignorado, que se heredan ignorados. Una trampa con orden
	// deja la acción por defecto; sin trampa, o tras trap -, la original, como en bash. Con
	// replace (exec), el shell interactivo pasa lo que tiene él, que solo deja ignoradas las fijas
	void signals_default(int replace) {
		check_ignored();
		for (int sig = 1; sig < NSIG; ++sig) {
			if (sig == SIGKILL || sig == SIGSTOP) continue;
			const char *trap = trap_command(sig);
			int original = g_ignored_at_start[sig];
			if (replace && shell.interactive && !shell.is_child) original = signal_hard_ignored(sig);
			// Las del terminal, como default_tty_job_signals de bash: ignoradas solo si quedan fijas
			if (sig == SIGTSTP || sig == SIGTTIN || sig == SIGTTOU) original = signal_hard_ignored(sig);
			int inherited = (original || g_async_ignored[sig]);
			if ((inherited && !trap) || (trap && !*trap))	signal(sig, SIG_IGN);
			else											signal(sig, SIG_DFL);
		}
	}

	// Los avisos pendientes de una señal se descartan, como al empezar cada orden interactiva
	void signals_reset_pending(void) {
		terminal.signal = 0;
		terminal.pending_interrupt = 0;
	}

#pragma endregion

#pragma region "Terminate"

	// El shell termina como si lo hubiera matado la señal: al salir, después de la trampa EXIT
	// y de liberar todo, se la manda a sí mismo con la acción por defecto, como bash
	void shell_die_by_signal(int sig) {
		shell.exit_signal = sig;
		shell.exit_code = 128 + sig;
		shell.exit = 1;
	}

	// SIGHUP al shell interactivo: SIGHUP a todos los trabajos, con SIGCONT a los detenidos, y
	// termina guardando el historial, como bash
	void shell_hangup(void) {
		terminal.pending_hangup = 0;
		jobs_hangup(1);
		shell_die_by_signal(SIGHUP);
		exit_error(E_END, 0, NULL, NULL, EE_FREE_NONE, EE_EXIT);
		exit(shell.exit_code);
	}

#pragma endregion
