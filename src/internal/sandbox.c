// Entorno acotado para el fuzzing del ejecutor con AFL++ (tests/fuzz/run.sh exec). Solo se
// compila con -DSH42_SANDBOX, en 42sh-afl. Cada entrada es un script que se ejecuta en un
// proceso nuevo, dentro de espacios de nombres propios de PID, usuario y montajes que monta
// run.sh. Aquí se limita lo que podría salirse de la entrada o confundirse con un fallo:
//		- no hay execve: un comando externo falla como un fichero sin permiso
//		- cada entrada puede crear SANDBOX_FORKS procesos en total; pasado el tope, fork falla
//		  con EAGAIN, como con ulimit -u, y así se prueba también ese camino
//		- kill solo llega a los procesos de la tabla de trabajos y sin las señales de un fallo
//		  (SIGSEGV, SIGABRT...) ni las que detienen, que dejarían la entrada colgada
//		- ulimit solo cambia los descriptores, y solo el límite blando: al salir vuelve al duro,
//		  porque LeakSanitizer necesita abrir ficheros de /proc (con ulimit -n 1 abortaba).
//		  Un límite de memoria o de pila bajo rompería
//		  ASan, uno de tiempo o de tamaño de fichero mataría al shell con una señal que AFL
//		  contaría como fallo, y uno de procesos (que cuenta todos los del usuario, también los
//		  de los otros fuzzers) no deja a LeakSanitizer crear su hilo al salir y aborta. El
//		  camino de un fork que falla ya lo prueba el tope de SANDBOX_FORKS
//		- un hijo muerto por una señal de fallo es un fallo del shell: el padre aborta, para
//		  que AFL lo vea aunque haya sido un subshell
//		- todo hijo muere con su padre, para que no queden procesos sueltos entre entradas

#ifdef SH42_SANDBOX

#pragma region "Includes"

	#include "internal/sandbox.h"
	#include "executor/jobs.h"

	#include <errno.h>
	#include <signal.h>
	#include <stdatomic.h>
	#include <stdio.h>
	#include <stdlib.h>
	#include <sys/mman.h>
	#include <sys/prctl.h>
	#include <sys/resource.h>
	#include <sys/wait.h>
	#include <unistd.h>

#pragma endregion

#pragma region "Variables"

	#define SANDBOX_FORKS	64

	// Compartido por todos los procesos de la entrada: se reserva después del fork de AFL
	static atomic_int	*g_forks;
	static pid_t		g_parent;
	static rlim_t		g_nofile_max;		// el límite duro de descriptores al empezar

#pragma endregion

#pragma region "Initialize"

	// Al salir, el límite blando de descriptores vuelve al duro, que ulimit no toca
	static void nofile_restore(void) {
		struct rlimit limit = { g_nofile_max, g_nofile_max };
		setrlimit(RLIMIT_NOFILE, &limit);
	}

	// Con el servidor de fork diferido de AFL, la inicialización del shell se hace una sola vez
	// y cada entrada empieza aquí, en un proceso nuevo
	void sandbox_initialize(void) {
		#ifdef __AFL_HAVE_MANUAL_CONTROL
			__AFL_INIT();
		#endif

		// Antes que el informe de LeakSanitizer, que se registró antes (atexit va al revés)
		struct rlimit limit;
		if (!getrlimit(RLIMIT_NOFILE, &limit)) g_nofile_max = limit.rlim_max;
		atexit(nofile_restore);

		g_forks = mmap(NULL, sizeof(*g_forks), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
		if (g_forks == MAP_FAILED) abort();
		atomic_store(g_forks, 0);
		g_parent = getpid();
	}

#pragma endregion

#pragma region "Fork"

	int sandbox_fork_allowed(void) {
		if (atomic_fetch_add(g_forks, 1) < SANDBOX_FORKS) return (1);
		errno = EAGAIN;
		return (0);
	}

	// En el hijo, nada más nacer: muere con su padre. Si el padre ya no está, sale
	void sandbox_child(void) {
		prctl(PR_SET_PDEATHSIG, SIGKILL);
		if (getppid() != g_parent) _exit(1);
		g_parent = getpid();
	}

#pragma endregion

#pragma region "Signals"

	static int crash_signal(int sig) {
		return (sig == SIGSEGV || sig == SIGABRT || sig == SIGBUS || sig == SIGILL || sig == SIGFPE || sig == SIGSYS || sig == SIGTRAP);
	}

	static int stop_signal(int sig) {
		return (sig == SIGSTOP || sig == SIGTSTP || sig == SIGTTIN || sig == SIGTTOU);
	}

	// Un PID de la tabla de trabajos, o el grupo de uno de ellos
	int sandbox_kill_allowed(pid_t pid, int sig) {
		if (crash_signal(sig) || stop_signal(sig)) return (errno = EPERM, 0);
		if (pid > 0 && job_of_pid(pid)) return (1);
		if (pid < -1) {
			t_job *job = job_of_pid(-pid);
			if (job && job->pgid == -pid) return (1);
		}
		errno = ESRCH;
		return (0);
	}

	void sandbox_child_status(pid_t pid, int status) {
		if (!WIFSIGNALED(status) || !crash_signal(WTERMSIG(status))) return;
		dprintf(STDERR_FILENO, "sandbox: el hijo %ld ha muerto por la señal %d\n", (long)pid, WTERMSIG(status));
		abort();
	}

#pragma endregion

#pragma region "Limits"

	int sandbox_rlimit_allowed(int resource) {
		if (resource == RLIMIT_NOFILE) return (1);
		errno = EPERM;
		return (0);
	}

	// El límite duro de descriptores se queda como estaba, para poder volver a él al salir
	void sandbox_rlimit(int resource, struct rlimit *rlim) {
		if (resource != RLIMIT_NOFILE) return;
		rlim->rlim_max = g_nofile_max;
		if (rlim->rlim_cur > g_nofile_max) rlim->rlim_cur = g_nofile_max;
	}

#pragma endregion

#endif
