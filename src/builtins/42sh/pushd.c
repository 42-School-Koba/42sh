#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_pushd_help(int format, int no_print) {
			char *name = "pushd";
			char *syntax = "pushd [-n] [+N | -N | dir]";
			char *description = "Add directories to stack.";
			char *msg =
				"    Adds a directory to the top of the directory stack, or rotates\n"
				"    the stack, making the new top of the stack the current working\n"
				"    directory.  With no arguments, exchanges the top two directories.\n\n"

				"    Options:\n"
				"      -n        Suppresses the normal change of directory when adding\n"
				"                directories to the stack, so only the stack is manipulated.\n\n"

				"    Arguments:\n"
				"      +N        Rotates the stack so that the Nth directory (counting\n"
				"                from the left of the list shown by `dirs', starting with\n"
				"                zero) is at the top.\n\n"

				"      -N        Rotates the stack so that the Nth directory (counting\n"
				"                from the right of the list shown by `dirs', starting with\n"
				"                zero) is at the top.\n\n"

				"      dir       Adds DIR to the directory stack at the top, making it the\n"
				"                new current working directory.\n\n"

				"    The `dirs' builtin displays the directory stack.\n\n"

				"    Exit Status:\n"
				"      Returns success unless an invalid argument is supplied or the\n"
				"      directory change fails.\n";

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
				"pushd 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Pushd"

	#define PUSHD_USAGE	"pushd [-n] [+N | -N | dir]"

	#pragma region "Change"

		static int usage_error(void) {
			dprintf(STDERR_FILENO, "pushd: usage: %s\n", PUSHD_USAGE);
			return (2);
		}

		// cd con los errores a nombre de pushd. args: lo que va detrás de cd
		static int change_directory(char **args) {
			int count = 1;
			while (args[count - 1]) count++;

			char **cd_argv = calloc((size_t)count + 1, sizeof(char *));
			cd_argv[0] = "pushd";
			for (int i = 1; i < count; ++i) cd_argv[i] = args[i - 1];
			int status = bt_cd(count, cd_argv);
			free(cd_argv);
			return (status);
		}

		// Como change_to_temp de bash: cd -- path y, si va bien, la pila
		static int change_to(const char *path) {
			if (!path) return (1);

			char	*args[3] = {"--", (char *)path, NULL};
			int		status = change_directory(args);
			if (!status) {
				dirs_print(0, 0, 0, 0);
				builtin_write_check("pushd", 0);
			}
			return (status);
		}

		static char *working_directory(void) {
			if (!shell.dirs.cwd) return (NULL);
			return (ft_strdup(shell.dirs.cwd));
		}

	#pragma endregion

	#pragma region "Rotate"

		// pushd +N o -N: la pila gira num veces, con el directorio actual como si fuera parte de
		// ella, y se va al que queda arriba
		static int rotate(long num, int no_cd) {
			char *temp = working_directory();

			while (num-- > 0) {
				char *top = dirs_take(dirs_length() - 1);
				dirs_add_bottom(temp);
				temp = top;
			}

			int status = 0;
			if (!no_cd) status = change_to(temp);
			free(temp);
			return (status);
		}

		// pushd sin argumentos: cambia el actual por el de arriba de la pila
		static int swap_top(void) {
			if (!dirs_length()) {
				error_print("pushd: no other directory");
				return (1);
			}

			char *current = working_directory();
			if (!current) return (1);

			int		top = dirs_length() - 1;
			char	*temp = ft_strdup(dirs_get(top));
			dirs_set(top, current);
			int status = change_to(temp);
			free(temp);
			return (status);
		}

	#pragma endregion

	// Como pushd_builtin de bash. -- al principio hace que todo lo demás vaya a cd
	int bt_pushd(int argc, char **argv) {
		(void)argc;
		if (argv[1] && !strcmp(argv[1], "--help"))		return (bt_pushd_help(HELP_NORMAL, 0));
		if (argv[1] && !strcmp(argv[1], "--version"))	return (version());

		int i = 1, skip_options = 0;
		if (argv[i] && !strcmp(argv[i], "--")) {
			i++;
			skip_options = 1;
		}
		if (!argv[i]) return (swap_top());

		int		no_cd = 0, rotating = 0;
		long	num = 0;
		for (; !skip_options && argv[i]; ++i) {
			const char *word = argv[i];

			if (!strcmp(word, "-n"))	{ no_cd = 1; continue; }
			if (!strcmp(word, "--"))	{ i++; break; }
			// pushd - es cd -
			if (!strcmp(word, "-"))		break;
			if (word[0] != '+' && word[0] != '-') break;

			if (!dirs_legal_number(word + 1, &num)) {
				error_print("pushd: %s: invalid number", word);
				return (usage_error());
			}
			if (word[0] == '-') num = dirs_length() - num;
			if (num > dirs_length() || num < 0) {
				if (!dirs_length())	error_print("pushd: directory stack empty");
				else				error_print("pushd: %s: directory stack index out of range", word);
				return (1);
			}
			rotating = 1;
		}

		if (rotating) return (rotate(num, no_cd));
		if (!argv[i]) return (0);

		char *current = working_directory();
		if (!current) return (1);

		int status = 0;
		if (!no_cd && skip_options)	status = change_directory(argv + 1);
		else if (!no_cd)			status = change_directory(argv + i);
		if (status) return (free(current), 1);

		if (no_cd) {
			free(current);
			current = ft_strdup(argv[i]);
		}
		dirs_add(current);
		free(current);
		dirs_print(0, 0, 0, 0);
		builtin_write_check("pushd", 0);
		return (0);
	}

#pragma endregion
