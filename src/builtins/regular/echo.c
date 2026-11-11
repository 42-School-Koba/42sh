#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "parser/lexer.h"

	#include <errno.h>
	#include <string.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_echo_help(int format, int no_print) {
			char *name = "echo";
			char *syntax = "echo [-neE] [arg ...]";
			char *description = " Write arguments to the standard output.";
			char *msg =
				"    Display the ARGs, separated by a single space character and followed by a\n"
				"    newline, on the standard output.\n\n"

				"    Options:\n"
				"      -n        do not append a newline\n"
				"      -e        enable interpretation of the following backslash escapes\n"
				"      -E        explicitly suppress interpretation of backslash escapes\n\n"

				"    `echo' interprets the following backslash-escaped characters:\n"
				"      \\a         alert (bell)\n"
				"      \\b         backspace\n"
				"      \\c         suppress further output\n"
				"      \\e         escape character\n"
				"      \\E         escape character\n"
				"      \\f         form feed\n"
				"      \\n         new line\n"
				"      \\r         carriage return\n"
				"      \\t         horizontal tab\n"
				"      \\v         vertical tab\n"
				"      \\          backslash\n"
				"      \\0nnn      the character whose ASCII code is NNN (octal).  NNN can be\n"
				"                 0 to 3 octal digits\n"
				"      \\xHH       the eight-bit character whose value is HH (hexadecimal).  HH\n"
				"                 can be one or two hex digits\n"
				"      \\uHHHH     the Unicode character whose value is the hexadecimal value HHHH.\n"
				"                 HHHH can be one to four hex digits.\n"
				"      \\UHHHHHHHH the Unicode character whose value is the hexadecimal value\n"
				"                 HHHHHHHH. HHHHHHHH can be one to eight hex digits.\n\n"

				"    Exit Status:\n"
				"      Returns success unless a write error occurs.\n";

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

#pragma endregion

#pragma region "Echo"

	// Como en bash, echo no usa getopt: solo son opciones las palabras del principio formadas
	// por - y letras de -neE. Lo demás, incluidos --, --help y -x, se escribe tal cual
	static int is_echo_option(const char *arg) {
		if (arg[0] != '-' || !arg[1]) return (0);

		for (size_t i = 1; arg[i]; ++i)
			if (!strchr("neE", arg[i])) return (0);
		return (1);
	}

	// Una palabra con los escapes de echo -e, como ansicstr de bash. 1 si lleva \c, que corta
	// la salida entera, también el salto de línea
	static int append_escaped(t_text *out, const char *arg) {
		for (size_t i = 0; arg[i]; ) {
			if (arg[i] != '\\' || !arg[i + 1]) {
				text_append(out, arg + i++, 1);
				continue;
			}

			char	bytes[8];
			size_t	len = 0;
			int		stop = 0;
			i++;
			i += ansic_escape(arg + i, bytes, &len, ESCAPE_ECHO, &stop);
			if (stop) return (1);
			text_append(out, bytes, len);
		}

		return (0);
	}

	int bt_echo(int argc, char **argv) {
		int newline = 1;
		int escapes = shell.options.xpg_echo;
		int i = 1;

		for (; i < argc && is_echo_option(argv[i]); ++i) {
			for (size_t j = 1; argv[i][j]; ++j) {
				if (argv[i][j] == 'n') newline = 0;
				if (argv[i][j] == 'e') escapes = 1;
				if (argv[i][j] == 'E') escapes = 0;
			}
		}

		// La salida puede llevar bytes nulos (\0): se junta con su longitud y se escribe de una vez
		t_text out = {0};
		for (; i < argc; ++i) {
			if (escapes && append_escaped(&out, argv[i])) {
				newline = 0;
				break;
			}
			if (!escapes) text_append(&out, argv[i], ft_strlen(argv[i]));
			if (i + 1 < argc) text_append(&out, " ", 1);
		}
		if (newline) text_append(&out, "\n", 1);

		// Como bash, un fallo al escribir (stdout cerrado o un disco lleno) se avisa y deja 1
		int failed = (out.len && write_all(STDOUT_FILENO, out.value, out.len));
		int error = errno;
		text_free(&out);
		if (failed) {
			error_print("echo: write error: %s", strerror(error));
			return (1);
		}

		return (0);
	}

#pragma endregion
