#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "parser/parser.h"
	#include "executor/jobs.h"
	#include "terminal/readinput/history.h"
	#include "internal/shell.h"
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
		startup_parse(argc, argv);
		signals_set();
		if (shell.mode == MD_INTERACTIVE) job_control_initialize();
		startup_rcfile();
		if (shell.mode == MD_INTERACTIVE) history_initialize();

		if (shell.mode == MD_ARGUMENT)		read_input((char *)shell.startup.command);
		else if (shell.mode == MD_FILE)		read_input((char *)shell.startup.script);
		else if (shell.mode == MD_STDIN)	read_input(NULL);
		else {
			// Con -i y la entrada desde un fichero no hay terminal donde mostrar el banner
			// El banner es un builtin: no tiene que ver los argumentos del shell
			char *banner[] = {"banner", NULL};
			if (isatty(STDIN_FILENO)) bt_banner(1, banner);
			while (!shell.exit && !read_input(NULL)) ;
		}

		exit_error(E_END, 0, NULL, NULL, EE_FREE_NONE, EE_EXIT);
	}

#pragma endregion
