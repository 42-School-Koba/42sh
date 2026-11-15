#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_popd_help(int format, int no_print) {
			char *name = "popd";
			char *syntax = "popd [-n] [+N | -N]";
			char *description = "Remove directories from stack.";
			char *msg =
				"\n"
				"Removes entries from the directory stack.  With no arguments, removes\n"
				"the top directory from the stack, and changes to the new top directory.\n"
				"\n"
				"Options:\n"
				"  -n\tSuppresses the normal change of directory when removing\n"
				"\t\tdirectories from the stack, so only the stack is manipulated.\n"
				"\n"
				"Arguments:\n"
				"  +N\tRemoves the Nth entry counting from the left of the list\n"
				"\t\tshown by `dirs', starting with zero.  For example: `popd +0'\n"
				"\t\tremoves the first directory, `popd +1' the second.\n"
				"\n"
				"  -N\tRemoves the Nth entry counting from the right of the list\n"
				"\t\tshown by `dirs', starting with zero.  For example: `popd -0'\n"
				"\t\tremoves the last directory, `popd -1' the next to last.\n"
				"\n"
				"The `dirs' builtin displays the directory stack.\n"
				"\n"
				"Exit Status:\n"
				"Returns success unless an invalid argument is supplied or the directory\n"
				"change fails.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"popd 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Popd"

	#define POPD_USAGE	"popd [-n] [+N | -N]"

	static int usage_error(void) {
		dprintf(STDERR_FILENO, "popd: usage: %s\n", POPD_USAGE);
		return (2);
	}

	static int range_error(const char *word) {
		if (!dirs_length())	error_print("popd: directory stack empty");
		else				error_print("popd: %s: directory stack index out of range", word);
		return (1);
	}

	// Como popd_builtin de bash: sin número, o con el que señala el de arriba, se va a él; con
	// otro, solo se quita de la pila
	int bt_popd(int argc, char **argv) {
		(void)argc;
		if (argv[1] && !strcmp(argv[1], "--help"))		return (bt_popd_help(HELP_NORMAL, 0));
		if (argv[1] && !strcmp(argv[1], "--version"))	return (version());

		int			no_cd = 0;
		long		which = 0;
		char		direction = '+';
		const char	*which_word = "";
		for (int i = 1; argv[i]; ++i) {
			const char *word = argv[i];

			if (!strcmp(word, "-n"))	{ no_cd = 1; continue; }
			if (!strcmp(word, "--"))	break;
			if (word[0] == '+' || word[0] == '-') {
				direction = word[0];
				if (!dirs_legal_number(word + 1, &which)) {
					error_print("popd: %s: invalid number", word);
					return (usage_error());
				}
				which_word = word;
				continue;
			}
			if (!*word) break;
			error_print("popd: %s: invalid argument", word);
			return (usage_error());
		}

		int count = dirs_length();
		if (which > count || which < -count || (!count && !which)) return (range_error(which_word));

		if ((direction == '+' && which == 0) || (direction == '-' && which == count)) {
			if (!no_cd) {
				char	*args[4] = {"popd", "--", (char *)dirs_get(count - 1), NULL};
				int		status = bt_cd(3, args);
				if (status) return (status);
			}
			free(dirs_take(count - 1));
		} else {
			long index = which;
			if (direction == '+') index = count - which;
			if (index < 0 || index > count) return (range_error(which_word));
			free(dirs_take((int)index));
		}

		dirs_print(0, 0, 0, 0);
		builtin_write_check("popd", 0);
		return (0);
	}

#pragma endregion
