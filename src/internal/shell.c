#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "terminal/readinput/history.h"
	#include "terminal/readinput/prompt.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <fcntl.h>

#pragma endregion

#pragma region "Variables"

	t_shell	shell;

#pragma endregion

#pragma region "Initialize"

	int initialize(const char **argv, const char **envp) {
		t_env *env = calloc(1, sizeof(t_env));
		if (!env) exit_error(E_NO_MEMORY, 1, NULL, NULL, EE_FREE_NONE, EE_EXIT);

		// Como bash, un nombre que empieza por - es un shell de login
		shell.login_shell = (argv[0][0] == '-');
		shell.name_exec = (argv[0][0] == '-') ? argv[0] + 1 : argv[0];
		shell.name_bin = strrchr(shell.name_exec, '/');
		shell.name_bin = (shell.name_bin) ? shell.name_bin + 1 : shell.name_exec;
		shell.name = (shell.login_shell) ? "-"PROYECTNAME : PROYECTNAME;

		// Los parámetros posicionales y $0 los deja startup_parse, según los argumentos
		shell.env = env;
		shell.env->argv0 = argv[0];
		shell.env->optpos = 1;
		shell.env->sourced = 0;
		shell.env->parent = NULL;

		//	uid, euid
		//	PS1, PS2
		//	column, row
		builtin_initialize();
		options_initialize();
		shell.options.login_shell = shell.login_shell;
		variable_initialize(shell.env, envp);
		shell.mode = MD_NO_INTERACTIVE;
		shell.pid = getpid();
		shell.parent_pid = getppid();
		shell.subshell_level = 0;
		shell.started = seconds_since(0);
		srand(shell.started);
		shell.dirs.cwd = get_cwd("shell-init");

		// Copias de la entrada y salidas estándar. Van a partir del 10 y se cierran en execve,
		// como las que guarda bash: ningún hijo las hereda y no ocupan los descriptores 3 a 9
		terminal.bk_stdin = fcntl(STDIN_FILENO, F_DUPFD_CLOEXEC, 10);
		terminal.bk_stdout = fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, 10);
		terminal.bk_stderr = fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, 10);
		prompt_initialize();
		//	Execute ~/.42shrc
		history_initialize();

		return (0);
	}

#pragma endregion