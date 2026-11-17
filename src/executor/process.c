#pragma region "Includes"

	#include "executor/executor.h"
	#include "terminal/terminal.h"
	#include "internal/shell.h"
	#include "internal/sandbox.h"
	#include "internal/trap.h"
	#include "utils/utils.h"

	#include <errno.h>
	#include <fcntl.h>
	#include <signal.h>
	#include <stdio.h>
	#include <string.h>
	#include <sys/stat.h>
	#include <sys/wait.h>
	#include <unistd.h>

	// Ancho de la columna del estado en los mensajes de una muerte por señal, como en bash
	#define LONGEST_SIGNAL_DESC	24
	// Lo que bash lee del principio de un fichero para decidir si es un script
	#define SAMPLE_SIZE			128
	// Lo que bash espera como mucho entre dos intentos de fork (FORKSLEEP_MAX)
	#define FORK_SLEEP_MAX		16
	// El código de un fork que ha fallado, antes de sumarle 128 (EX_NOEXEC de bash)
	#define SPAWN_FAILED		126

#pragma endregion

#pragma region "Spawn"

	// Un hijo que ejecuta un subshell, un compuesto o algo en segundo plano es un subshell más.
	// BASH_SUBSHELL lo cuenta, como en bash. Un comando simple de un pipeline no.
	void subshell_enter(void) {
		char level[32];

		// Un subshell no ve los trabajos del padre, como bash; un comando simple de un pipeline,
		// sí (jobs | wc)
		jobs_clear();

		shell.subshell_level++;
		snprintf(level, sizeof(level), "%d", shell.subshell_level);
		variable_scalar_set(shell.env, "BASH_SUBSHELL", level, 0, VAR_NONE, 0);
	}

	// Como bash: sin procesos libres (EAGAIN), recoge los hijos que ya han terminado, avisa y
	// vuelve a probar al cabo de 1, 2, 4 y 8 segundos. Una señal corta la espera. En el
	// fuzzing del ejecutor no se espera
	static pid_t fork_with_retries(void) {
		unsigned int delay = 1;

		while (1) {
			pid_t pid = -1;
			if (sandbox_fork_allowed()) pid = fork();
			#ifdef SH42_SANDBOX
				return (pid);
			#endif
			if (pid >= 0 || errno != EAGAIN || delay >= FORK_SLEEP_MAX) return (pid);

			jobs_reap();
			error_print_system("fork: retry: %s", strerror(EAGAIN));
			if (sleep(delay)) {
				errno = EAGAIN;
				return (-1);
			}
			delay <<= 1;
		}
	}

	// El fork de todos los hijos. Lo usa job_spawn, que pone el grupo de procesos, vacía la
	// tabla de trabajos y devuelve las señales a su acción por defecto en el hijo. Si no hay
	// forma de crear el hijo, como bash (throw_to_top_level), la orden no sigue: un script
	// termina y el modo interactivo vuelve al prompt, con 126 + 128. Quien llama no cambia el
	// código
	pid_t spawn(void) {
		fflush(stdout);
		fflush(stderr);

		pid_t pid = fork_with_retries();
		if (pid < 0) {
			error_print_system("fork: %s", strerror(errno));
			shell.exit_code = SPAWN_FAILED;
			executor_throw_to_top();
			return (-1);
		}
		if (pid == 0) {
			shell.is_child = 1;
			sandbox_child();
		}
		return (pid);
	}

#pragma endregion

#pragma region "Wait"

	#pragma region "Status"

		// Como printable_job_status de bash: Done, Exit N o el nombre de la señal
		static void status_text(int status, char *out, size_t size) {
			if (WIFSIGNALED(status))			snprintf(out, size, "%s", signal_description(WTERMSIG(status)));
			else if (WEXITSTATUS(status))		snprintf(out, size, "Exit %d", WEXITSTATUS(status));
			else								snprintf(out, size, "Done");
		}

		// El código de salida de un estado de waitpid: 128+n si lo ha matado o detenido una señal
		int status_code(int status) {
			if (WIFEXITED(status))		return (WEXITSTATUS(status));
			if (WIFSIGNALED(status))	return (128 + WTERMSIG(status));
			if (WIFSTOPPED(status))		return (128 + WSTOPSIG(status));
			return (1);
		}

	#pragma endregion

	#pragma region "Signal Report"

		// Una línea por proceso, como print_pipeline de bash en formato no interactivo. El
		// primero lleva el prefijo de los errores y los demás una barra delante de la orden. El
		// estado de un proceso que acaba igual que el primero no se repite
		static void report_line(const t_process *process, const t_process *first) {
			char status[128];

			status_text(process->status, status, sizeof(status));
			if (process != first && process->status == first->status) status[0] = '\0';

			int width = (int)strlen(status);
			if (!width) width = 2;
			int padding = LONGEST_SIGNAL_DESC - width;
			if (padding < 0) padding = -padding;

			const char *core = "";
			if (WIFSIGNALED(process->status) && WCOREDUMP(process->status)) core = "(core dumped) ";

			const char *command = process->text;
			if (!command) command = "";

			if (process == first)	dprintf(STDERR_FILENO, "%s: %5ld %s%*s%s%s\n", error_prefix(), (long)process->pid, status, padding, "", core, command);
			else					dprintf(STDERR_FILENO, "     %5ld %s%*s%s| %s\n", (long)process->pid, status, padding, "", core, command);
		}

		// Como bash, cuando el proceso que da el código lo ha matado una señal que no es SIGINT
		// ni SIGPIPE. Un trabajo en primer plano: en modo interactivo o con SIGTERM, solo el
		// nombre de la señal, y si no, la lista de los procesos con su PID, su estado y su orden.
		// Ctrl+C en modo interactivo deja el salto de línea. Uno en segundo plano, siempre la lista
		void signal_report(const t_process *processes, const t_process *deciding, int background) {
			const int status = deciding->status;

			if (!WIFSIGNALED(status)) return;

			const int sig = WTERMSIG(status);
			if (sig == SIGPIPE) return;
			if (sig == SIGINT) {
				if (shell.interactive && !background) write(STDERR_FILENO, "\n", 1);
				return;
			}

			// Con la señal atrapada en el shell (con orden o ignorada), el aviso corto, y de un trabajo
			// en segundo plano ninguno, como bash
			if (background && trap_command(sig)) return;
			if (!background && (shell.interactive || sig == SIGTERM || trap_command(sig))) {
				const char *core = "";
				if (WCOREDUMP(status)) core = " (core dumped)";
				dprintf(STDERR_FILENO, "%s%s\n", signal_description(sig), core);
				return;
			}

			for (const t_process *process = processes; process; process = process->next)
				report_line(process, processes);
		}

	#pragma endregion

#pragma endregion

#pragma region "Exec"

	#pragma region "Child Exit"

		// Un hijo que no ha podido hacer execve sale liberando todo, como el shell
		void child_exit(int exit_code) {
			shell.exit_code = exit_code;
			exit_error(NOTHING, 0, NULL, NULL, EE_FREE_NONE, EE_EXIT);
			_exit(exit_code);
		}

	#pragma endregion

	#pragma region "Sample"

		// Las primeras líneas del fichero, para ver si es un binario o un script con #!
		static int read_sample(const char *path, char *sample) {
			int fd = open(path, O_RDONLY | O_CLOEXEC);
			if (fd < 0) return (-1);

			ssize_t len = read(fd, sample, SAMPLE_SIZE);
			close(fd);
			if (len < 0) return (-1);
			return ((int)len);
		}

		// Como bash: un ELF, o un NUL en la primera línea (en cualquier parte si empieza por #!)
		static int is_binary(const char *sample, int len) {
			if (len >= 4 && !memcmp(sample, "\177ELF", 4)) return (1);
			if (len >= 2 && sample[0] == '#' && sample[1] == '!') return (memchr(sample, '\0', len) != NULL);

			for (int i = 0; i < len; ++i) {
				if (sample[i] == '\n') return (0);
				if (sample[i] == '\0') return (1);
			}
			return (0);
		}

	#pragma endregion

	#pragma region "Script"

		// Un fichero ejecutable sin #! que el sistema no sabe ejecutar es un script del shell.
		// bash lo ejecuta en el hijo después de vaciar el shell: sin variables sin exportar, sin
		// alias y con las opciones por defecto. Eso es un 42sh nuevo con el mismo entorno, así
		// que se lanza el propio 42sh y el proceso queda limpio. SHLVL sube uno, también como en bash
		static void exec_script(const char *path, char **argv, char **envp) {
			char	sample[SAMPLE_SIZE];
			int		len = read_sample(path, sample);

			if (len == 0) child_exit(0);
			if (len > 0 && is_binary(sample, len)) {
				error_print("%s: cannot execute binary file: %s", path, strerror(ENOEXEC));
				child_exit(126);
			}

			char	self[4096];
			ssize_t	self_len = readlink("/proc/self/exe", self, sizeof(self) - 1);
			if (self_len <= 0) return;
			self[self_len] = '\0';

			int count = 0;
			while (argv[count]) count++;

			char **script_argv = calloc(count + 3, sizeof(char *));
			if (!script_argv) return;
			// El script se ejecuta sin restricciones, como en bash: el nombre r42sh no pasa
			script_argv[0] = (char *)((shell_restricted_name()) ? PROYECTNAME : shell.name_exec);
			script_argv[1] = "--";
			script_argv[2] = (char *)path;
			for (int i = 1; i < count; ++i) script_argv[i + 2] = argv[i];

			execve(self, script_argv, envp);
			free(script_argv);
		}

	#pragma endregion

	#pragma region "Interpreter"

		// El intérprete de la línea #!, para el mensaje de bad interpreter
		static void bad_interpreter(const char *path, int error) {
			char	sample[SAMPLE_SIZE];
			int		len = read_sample(path, sample);

			if (len > 2 && sample[0] == '#' && sample[1] == '!') {
				sample[len - 1] = '\0';
				char *start = sample + 2;
				while (*start == ' ' || *start == '\t') start++;
				char *end = start;
				while (*end && *end != ' ' && *end != '\t' && *end != '\n') end++;
				*end = '\0';
				error_print("%s: %s: bad interpreter: %s", path, start, strerror(error));
				return;
			}
			error_print("%s: %s", path, strerror(error));
		}

	#pragma endregion

	#pragma region "Error"

		// Los mensajes de bash cuando execve falla. 127 si el fichero no existe y 126 si no se
		// puede ejecutar
		static int exec_error(const char *path, int error) {
			struct stat	info;
			int			exists = !stat(path, &info);

			if (exists && S_ISDIR(info.st_mode)) {
				error_print("%s: %s", path, strerror(EISDIR));
				return (126);
			}
			if (!exists || access(path, X_OK) || error == E2BIG || error == ENOMEM) {
				error_print("%s: %s", path, strerror(error));
				return ((error == ENOENT) ? 127 : 126);
			}
			if (error == ENOENT) {
				error_print("%s: cannot execute: required file not found", path);
				return (127);
			}

			bad_interpreter(path, error);
			return (126);
		}

	#pragma endregion

	#pragma region "Exec File"

		// Sustituye el proceso por el fichero. Si no puede, avisa y devuelve el código de bash,
		// con errno el error de execve. Lo usan el hijo de un comando externo y exec
		int exec_replace(const char *path, char **argv, char **envp) {
			#ifdef SH42_SANDBOX
				// En el fuzzing del ejecutor no se ejecuta ningún fichero
				(void)argv; (void)envp;
				errno = EACCES;
			#else
				execve(path, argv, envp);
			#endif

			int error = errno;
			if (error == ENOEXEC) {
				exec_script(path, argv, envp);
				error = ENOEXEC;
			}

			int exit_code = exec_error(path, error);
			errno = error;
			return (exit_code);
		}

		// En el hijo: ejecuta el fichero y, si no puede, avisa y sale liberando todo
		void exec_file(const char *path, char **argv, char **envp) {
			child_exit(exec_replace(path, argv, envp));
		}

	#pragma endregion

#pragma endregion
