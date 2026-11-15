#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_dirs_help(int format, int no_print) {
			char *name = "dirs";
			char *syntax = "dirs [-clpv] [+N] [-N]";
			char *description = "Display directory stack.";
			char *msg =
				"    Display the list of currently remembered directories.  Directories\n"
				"    find their way onto the list with the `pushd' command; you can get\n"
				"    back up through the list with the `popd' command.\n\n"

				"    Options:\n"
				"      -c        clear the directory stack by deleting all of the elements\n"
				"      -l        do not print tilde-prefixed versions of directories relative\n"
				"                to your home directory\n"
				"      -p        print the directory stack with one entry per line\n"
				"      -v        print the directory stack with one entry per line prefixed\n"
				"                with its position in the stack\n\n"

				"    Arguments:\n"
				"      +N        Displays the Nth entry counting from the left of the list\n"
				"                shown by dirs when invoked without options, starting with\n"
				"                zero.\n\n"

				"      -N        Displays the Nth entry counting from the right of the list\n"
				"                shown by dirs when invoked without options, starting with\n"
				"                zero.\n\n"

				"    Exit Status:\n"
				"      Returns success unless an invalid option is supplied or an error occurs.\n";

			if (!no_print) print(STDOUT_FILENO, NULL, P_RESET);

				if (format == HELP_SYNTAX) {
					print(STDOUT_FILENO, ft_strjoin(name, ": ",   J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(syntax, "\n", J_FREE_NONE), P_FREE_JOIN);
				}

				if (format == HELP_DESCRIPTION) {
					print(STDOUT_FILENO, ft_strjoin(name, " - ",       J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(description, "\n", J_FREE_NONE), P_FREE_JOIN);
				}

				if (format == HELP_NORMAL) {
					print(STDOUT_FILENO, ft_strjoin(name, ": ",                      J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(syntax, "\n",                    J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(msg, "\n",                       J_FREE_NONE), P_FREE_JOIN);
				}

				if (format == HELP_MANPAGE) {
					print(STDOUT_FILENO, "NAME\n",                                                 P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", name, " - ",         J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(description, "\n\n",             J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, "SYNOPSYS\n",                                             P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", syntax, "\n\n",      J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, "DESCRIPTION\n",                                          P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(msg, "\n\n",                     J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, "SEE ALSO\n    42sh(1)\n\n",                              P_JOIN);
				}

			if (!no_print) print(STDOUT_FILENO, NULL, P_PRINT);

			return (0);
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"dirs 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Dirs"

	#define DIRS_USAGE	"dirs [-clpv] [+N] [-N]"

	#pragma region "Arguments"

		static int usage_error(void) {
			dprintf(STDERR_FILENO, "dirs: usage: %s\n", DIRS_USAGE);
			return (2);
		}

		// Como get_dirstack_index de bash: el elemento de +N o -N contado desde el fondo de la pila,
		// o -1 si no existe. index_flag: 1 contado desde el actual, 2 desde el fondo
		static int stack_index(long number, int sign, int *index_flag) {
			int count = dirs_length();

			*index_flag = 2;
			if (sign > 0) *index_flag = 1;
			if (number == 0 && sign > 0) return (0);
			if (number == count) {
				*index_flag = 1;
				if (sign > 0) *index_flag = 2;
				return (0);
			}
			if (number < 0 || number > count) return (-1);
			if (sign > 0) return (count - (int)number);
			return ((int)number);
		}

	#pragma endregion

	// Como dirs_builtin de bash: las opciones y +N o -N en cualquier orden, cada una en su
	// palabra. Una palabra como -x, que no es una opción, es un -N mal escrito: invalid number
	int bt_dirs(int argc, char **argv) {
		int			longform = 0, clear = 0, vflag = 0, index_flag = 0, desired = -1;
		const char	*number_text = "";

		(void)argc;
		for (int i = 1; argv[i]; ++i) {
			const char *word = argv[i];

			if (i == 1 && !strcmp(word, "--help"))		return (bt_dirs_help(HELP_NORMAL, 0));
			if (i == 1 && !strcmp(word, "--version"))	return (version());
			if (!strcmp(word, "-l"))		{ longform = 1; continue; }
			if (!strcmp(word, "-c"))		{ clear = 1; continue; }
			if (!strcmp(word, "-v"))		{ vflag |= 2; continue; }
			if (!strcmp(word, "-p"))		{ vflag |= 1; continue; }
			if (!strcmp(word, "--"))		break;
			if (word[0] != '+' && word[0] != '-') {
				error_print("dirs: %s: invalid option", word);
				return (usage_error());
			}

			long number = 0;
			if (!dirs_legal_number(word + 1, &number)) {
				error_print("dirs: %s: invalid number", word);
				return (usage_error());
			}
			number_text = word + 1;
			int sign = 1;
			if (word[0] == '-') sign = -1;
			desired = stack_index(number, sign, &index_flag);
		}

		if (clear) {
			dirs_clear();
			return (0);
		}
		if (index_flag && (desired < 0 || desired > dirs_length())) {
			if (!dirs_length())	error_print("dirs: directory stack empty");
			else				error_print("dirs: %s: directory stack index out of range", number_text);
			return (1);
		}

		dirs_print(index_flag, desired, vflag, longform);
		return (builtin_write_check("dirs", 0));
	}

#pragma endregion
