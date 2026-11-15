#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_dots_help(int format, int no_print) {
			char *name = ":";
			char *syntax = ":";
			char *description = "Null command.";
			char *msg =
				"\n"
				"No effect; the command does nothing.\n"
				"\n"
				"Exit Status:\n"
				"Always succeeds.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

#pragma endregion

#pragma region "Dots"

	// Como en bash, : no mira sus argumentos: ni opciones ni --help
	int bt_dots(int argc, char **argv) {
		(void) argc;
		(void) argv;

		return (0);
	}

#pragma endregion
