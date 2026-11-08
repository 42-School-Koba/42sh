#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "parser/parser.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <locale.h>

#pragma endregion

#pragma region "Read Input"

	// Lee y ejecuta la entrada: en modo interactivo, una orden; en el resto, toda la entrada
	int read_input(char *value) {
		signals_set();

		if (shell.mode == MD_INTERACTIVE)	return (interactive_input());
		return (no_interactive_input(value));
	}

#pragma endregion

#pragma region "Main"

	int main(int argc, const char **argv, const char **envp) {
		// Los anchos de los caracteres del editor salen de wcwidth, que depende del locale
		setlocale(LC_ALL, "");
		initialize(argc, argv, envp);

		if (argc == 2 && !strcmp(argv[1], "-c")) {
			exit_error(E_START_ARGS, 2, NULL, NULL, EE_FREE_NONE, EE_EXIT);
		} else if (argc > 2 && !strcmp(argv[1], "-c")) {
			shell.mode = MD_ARGUMENT;
			read_input((char *)argv[2]);
		} else if (argc > 1 && strcmp(argv[1], "-c")) {
			shell.mode = MD_FILE;
			read_input((char *)argv[1]);
		} else if (!isatty(STDIN_FILENO)) {
			shell.mode = MD_STDIN;
			read_input(NULL);
		} else {
			option_set("history", 1, O_SET);
			option_set("histexpand", 1, O_SET);
			option_set("expand_aliases", 1, O_SHOPT);
			shell.mode = MD_INTERACTIVE;
			bt_banner(argc, (char **)argv);
			while (!shell.exit && !read_input(NULL)) ;
		}

		if (terminal.signal) shell.exit_code = 128 + terminal.signal;
		exit_error(E_END, 0, NULL, NULL, EE_FREE_NONE, EE_EXIT);
	}

#pragma endregion
