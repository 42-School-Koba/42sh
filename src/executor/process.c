#pragma region "Includes"

	#include "executor/executor.h"
	#include "terminal/terminal.h"
	#include "internal/shell.h"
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

#pragma endregion

#pragma region "Spawn"

	// Todos los hijos salen de aquí. El hijo vuelve a la acción por defecto de las señales que
	// el shell cambia. El control de trabajos (etapa 4) pondrá aquí el grupo de procesos
	pid_t spawn(void) {
		fflush(stdout);
		fflush(stderr);

		pid_t pid = fork();
		if (pid < 0) {
			error_print("fork: %s", strerror(errno));
			return (-1);
		}
		if (pid) return (pid);

		shell.is_child = 1;
		shell.subshell_level++;
		signals_default();
		return (0);
	}

	// Las señales que el shell cambia vuelven a su acción por defecto, antes de un execve: una
	// señal ignorada se hereda
	void signals_default(void) {
		signal(SIGINT, SIG_DFL);
		signal(SIGQUIT, SIG_DFL);
		signal(SIGTSTP, SIG_DFL);
		signal(SIGTERM, SIG_DFL);
		signal(SIGWINCH, SIG_DFL);
	}

#pragma endregion

#pragma region "Wait"

	#pragma region "Signal Message"

		// Como bash sin control de trabajos. En modo no interactivo, una línea con el pid y la
		// orden, salvo SIGINT, SIGPIPE y SIGTERM. SIGTERM, y en modo interactivo todas las demás,
		// solo con el nombre de la señal. Ctrl+C en modo interactivo deja el salto de línea
		static void signal_message(int status, pid_t pid, const char *command) {
			const int	sig = WTERMSIG(status);
			const char	*description = strsignal(sig);
			const char	*core = "";

			if (WCOREDUMP(status)) core = " (core dumped)";
			if (sig == SIGPIPE) return;
			if (sig == SIGINT) {
				if (shell.mode == MD_INTERACTIVE) write(STDERR_FILENO, "\n", 1);
				return;
			}

			if (shell.mode == MD_INTERACTIVE || sig == SIGTERM) {
				dprintf(STDERR_FILENO, "%s%s\n", description, core);
				return;
			}

			int padding = LONGEST_SIGNAL_DESC - (int)strlen(description);
			if (padding < 0) padding = -padding;
			if (*core) core = "(core dumped) ";
			dprintf(STDERR_FILENO, "%s: %5ld %s%*s%s%s\n", error_prefix(), (long)pid, description, padding, "", core, command);
		}

	#pragma endregion

	#pragma region "Wait"

		// Espera al hijo y devuelve su código de salida, o 128+n si lo ha matado una señal
		int wait_child(pid_t pid, const char *command) {
			int status = 0;

			while (waitpid(pid, &status, 0) < 0) {
				if (errno != EINTR) return (1);
			}

			if (WIFEXITED(status)) return (WEXITSTATUS(status));
			if (WIFSIGNALED(status)) {
				signal_message(status, pid, command);
				return (128 + WTERMSIG(status));
			}
			return (1);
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
			script_argv[0] = (char *)shell.name_exec;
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
			execve(path, argv, envp);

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
