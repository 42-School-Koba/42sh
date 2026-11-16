#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "parser/parser.h"
	#include "executor/jobs.h"
	#include "terminal/readinput/history.h"
	#include "internal/shell.h"
	#include "internal/mail.h"
	#include "internal/sandbox.h"
	#include "utils/utils.h"

	#include <locale.h>

#pragma endregion

#pragma region "Read Input"

	// Lee y ejecuta la entrada: en modo interactivo, una orden; en el resto, toda la entrada
	int read_input(char *value) {
		signals_reset_pending();

		if (shell.mode == MD_INTERACTIVE)	return (interactive_input());
		return (no_interactive_input(value));
	}

#pragma endregion

#pragma region "Main"

	int main(int argc, const char **argv, const char **envp) {
		// La base de la pila, para la guarda de anidamiento de las funciones, eval y .
		shell.stack_base = __builtin_frame_address(0);
		// En el fuzzing del ejecutor, cada entrada empieza aquí en un proceso nuevo
		sandbox_initialize();
		// Los anchos de los caracteres del editor salen de wcwidth, que depende del locale
		setlocale(LC_ALL, "");
		initialize(argv, envp);
		posix_startup(envp);
		startup_parse(argc, argv);
		posix_import(envp);
		ignoreeof_import(envp);
		signals_set();
		if (shell.interactive) job_control_initialize();
		startup_profile();
		startup_rcfile();
		if (!shell.exit) startup_env();
		if (!shell.exit) startup_debugger();
		// Las restricciones empiezan después del fichero de arranque, como en bash
		if (shell.options.restricted_shell) shell_restrict();
		if (shell.interactive) history_histchars_init();
		if (shell.mode == MD_INTERACTIVE) history_initialize();
		if (shell.interactive) mail_initialize();

		if (shell.mode == MD_ARGUMENT)		read_input((char *)shell.startup.command);
		else if (shell.mode == MD_FILE)		read_input((char *)shell.startup.script);
		else if (shell.mode == MD_STDIN)	read_input(NULL);
		// El banner no sale al arrancar: quien lo quiera, pone banner en ~/.42shrc
		else while (!shell.exit && !read_input(NULL)) ;

		exit_error(E_END, 0, NULL, NULL, EE_FREE_NONE, EE_EXIT);
	}

#pragma endregion
