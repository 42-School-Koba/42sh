#define _GNU_SOURCE

#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "terminal/readinput/history.h"
	#include "terminal/readinput/prompt.h"
	#include "internal/shell.h"
	#include "executor/function.h"
	#include "internal/builtin.h"
	#include "utils/utils.h"

	#include <unistd.h>

#pragma endregion

#pragma region "Variables"

	t_shell				shell;
	static const char	**g_envp;		// el entorno del arranque, hasta importar las funciones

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
		shell.running_setuid = (getuid() != geteuid() || getgid() != getegid());
		shell.started = seconds_since(0);
		srand(shell.started);

		builtin_initialize();
		options_initialize();
		shell.options.login_shell = shell.login_shell;
		variable_initialize(shell.env, envp);
		g_envp = envp;
		shell.mode = MD_NO_INTERACTIVE;
		shell.subshell_level = 0;
		shell.dirs.cwd = get_cwd("shell-init");

		return (0);
	}

#pragma endregion

#pragma region "Privileged"

	// Como disable_priv_mode de bash: el usuario y el grupo efectivos pasan a ser los reales.
	// Al arrancar, EUID ya existe y se corrige; después, como en bash, se queda como estaba
	void shell_drop_privileges(int startup) {
		uid_t uid = getuid();
		gid_t gid = getgid();

		if (setresuid(uid, uid, uid) < 0) error_print_system("cannot set uid to %d: effective uid %d", (int)uid, (int)geteuid());
		if (setresgid(gid, gid, gid) < 0) error_print_system("cannot set gid to %d: effective gid %d", (int)gid, (int)getegid());
		shell.euid = geteuid();
		if (!startup) return;

		t_var *euid = variable_get(shell.env, "EUID", 0);
		char *value = ft_itoa(shell.euid);
		if (euid && value) {
			free(euid->data.scalar);
			euid->data.scalar = value;
		}
		else free(value);
		shell.error = 0;
	}

	// Lo que se importa del entorno después de las opciones de la línea de órdenes, como bash:
	// las opciones de SHELLOPTS y BASHOPTS y las funciones, salvo en modo privilegiado (-p) o si
	// el usuario o el grupo real y el efectivo no coinciden. En ese caso tampoco valen CDPATH ni
	// GLOBIGNORE del entorno, y sin -p se pasa al usuario y al grupo reales
	void shell_import_environment(void) {
		// Arrancado restringido tampoco se importan, como en bash
		shell.options.restricted_shell = (shell.startup.restricted || shell_restricted_name());
		int privileged = (shell.options.privileged || shell.running_setuid || shell.options.restricted_shell);

		dynamic_import_options(privileged);
		functions_import(g_envp, privileged);
		g_envp = NULL;
		if (!shell.running_setuid) return;

		variable_unset(shell.env, "CDPATH", 0);
		variable_unset(shell.env, "GLOBIGNORE", 0);
		shell.error = 0;
		if (!shell.options.privileged) shell_drop_privileges(1);
	}

#pragma endregion

#pragma region "Restricted"

	// Invocado como r42sh, también como shell de login (-r42sh), como rbash
	int shell_restricted_name(void) {
		return (shell.name_bin && !strcmp(shell.name_bin, "r42sh"));
	}

	// El modo restringido, como maybe_make_restricted de bash: PATH, SHELL, ENV, BASH_ENV y
	// HISTFILE pasan a ser de solo lectura (las que no existen, declaradas sin valor)
	void shell_restrict(void) {
		const char *names[] = { "PATH", "SHELL", "ENV", "BASH_ENV", "HISTFILE", NULL };

		for (int i = 0; names[i]; ++i) declare_attribute(names[i], VAR_READONLY, 0, 0, "readonly");
		shell.error = 0;
		shell.restricted = 1;
	}

#pragma endregion

