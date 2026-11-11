#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "terminal/readinput/history.h"
	#include "terminal/readinput/prompt.h"
	#include "internal/shell.h"
	#include "executor/function.h"
	#include "utils/utils.h"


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
		shell.env->sourced = 0;
		shell.env->parent = NULL;

		// PPID, UID, EUID y SECONDS se crean con las variables: antes hay que conocerlos
		shell.pid = getpid();
		shell.parent_pid = getppid();
		shell.uid = getuid();
		shell.euid = geteuid();
		shell.started = seconds_since(0);
		srand(shell.started);

		builtin_initialize();
		options_initialize();
		shell.options.login_shell = shell.login_shell;
		variable_initialize(shell.env, envp);
		functions_import(envp);
		shell.mode = MD_NO_INTERACTIVE;
		shell.subshell_level = 0;
		shell.dirs.cwd = get_cwd("shell-init");

		prompt_initialize();
		//	Execute ~/.42shrc
		history_initialize();

		return (0);
	}

#pragma endregion