#pragma region "Includes"

	#include "executor/executor.h"
	#include "executor/function.h"
	#include "internal/error.h"
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

	#include <string.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Bracket"

		#pragma region "Help"

			int bt_bracket_help(int format, int no_print) {
				char *name = "[";
				char *syntax = "[ arg... ]";
				char *description = "Evaluate conditional expression.";
				char *msg = 
					"    This is a synonym for the \"test\" builtin, but the last argument must\n"
					"    be a literal `]', to match the opening `['.  See `help test'.\n";

				if (!no_print) print(STDOUT_FILENO, NULL, P_RESET);

				if (format == HELP_SYNTAX) {
					print(STDOUT_FILENO, ft_strjoin(name, ": ", 0),   P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(syntax, "\n", 0), P_FREE_JOIN);
				}

				if (format == HELP_DESCRIPTION) {
					print(STDOUT_FILENO, ft_strjoin(name, " - ", 0),       P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(description, "\n", 0), P_FREE_JOIN);
				}

				if (format == HELP_NORMAL) {
					print(STDOUT_FILENO, ft_strjoin(name, ": ", 0),                      P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(syntax, "\n", 0),                    P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", 0), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(msg, "\n", 0),                       P_FREE_JOIN);
				}

				if (format == HELP_MANPAGE) {
					print(STDOUT_FILENO, "NAME\n",                                       P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", name, " - ", 0),         P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(description, "\n\n", 0),             P_FREE_JOIN);
					print(STDOUT_FILENO, "SYNOPSYS\n",                                   P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", syntax, "\n\n", 0),      P_FREE_JOIN);
					print(STDOUT_FILENO, "DESCRIPTION\n",                                P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", 0), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(msg, "\n\n", 0),                     P_FREE_JOIN);
					print(STDOUT_FILENO, "SEE ALSO\n    42sh(1)\n\n",                    P_JOIN);
				}

				if (!no_print) print(STDOUT_FILENO, NULL, P_PRINT);

				return (0);
			}

		#pragma endregion

	#pragma endregion

	#pragma region "Help"

		int bt_test_help(int format, int no_print) {
			char *name = "test";
			char *syntax = "test [expr]";
			char *description = "Evaluate conditional expression.";
			char *msg =
				"    Exits with a status of 0 (true) or 1 (false) depending on\n"
				"    the evaluation of EXPR.  Expressions may be unary or binary.  Unary\n"
				"    expressions are often used to examine the status of a file.  There\n"
				"    are string operators and numeric comparison operators as well.\n\n"

				"    The behavior of test depends on the number of arguments.  Read the\n"
				"    bash manual page for the complete specification.\n\n"

				"    File operators:\n\n"

				"      -a FILE        True if file exists.\n"
				"      -b FILE        True if file is block special.\n"
				"      -c FILE        True if file is character special.\n"
				"      -d FILE        True if file is a directory.\n"
				"      -e FILE        True if file exists.\n"
				"      -f FILE        True if file exists and is a regular file.\n"
				"      -g FILE        True if file is set-group-id.\n"
				"      -h FILE        True if file is a symbolic link.\n"
				"      -L FILE        True if file is a symbolic link.\n"
				"      -k FILE        True if file has its `sticky' bit set.\n"
				"      -p FILE        True if file is a named pipe.\n"
				"      -r FILE        True if file is readable by you.\n"
				"      -s FILE        True if file exists and is not empty.\n"
				"      -S FILE        True if file is a socket.\n"
				"      -t FD          True if FD is opened on a terminal.\n"
				"      -u FILE        True if the file is set-user-id.\n"
				"      -w FILE        True if the file is writable by you.\n"
				"      -x FILE        True if the file is executable by you.\n"
				"      -O FILE        True if the file is effectively owned by you.\n"
				"      -G FILE        True if the file is effectively owned by your group.\n"
				"      -N FILE        True if the file has been modified since it was last read.\n\n"

				"      FILE1 -nt FILE2  True if file1 is newer than file2 (according to\n"
				"                       modification date).\n\n"

				"      FILE1 -ot FILE2  True if file1 is older than file2.\n\n"

				"      FILE1 -ef FILE2  True if file1 is a hard link to file2.\n\n"

				"    All file operators except -h and -L are acting on the target of a symbolic\n"
				"    link, not on the symlink itself, if FILE is a symbolic link.\n\n"

				"    String operators:\n\n"

				"      -z STRING      True if string is empty.\n\n"

				"      -n STRING\n"
				"         STRING      True if string is not empty.\n\n"

				"      STRING1 = STRING2\n"
				"                     True if the strings are equal.\n"
				"      STRING1 != STRING2\n"
				"                     True if the strings are not equal.\n"
				"      STRING1 < STRING2\n"
				"                     True if STRING1 sorts before STRING2 lexicographically.\n"
				"      STRING1 > STRING2\n"
				"                     True if STRING1 sorts after STRING2 lexicographically.\n\n"

				"    Other operators:\n\n"

				"      -o OPTION      True if the shell option OPTION is enabled.\n"
				"      -v VAR         True if the shell variable VAR is set.\n"
				"      -R VAR         True if the shell variable VAR is set and is a name\n"
				"                     reference.\n"
				"      ! EXPR         True if expr is false.\n"
				"      EXPR1 -a EXPR2 True if both expr1 AND expr2 are true.\n"
				"      EXPR1 -o EXPR2 True if either expr1 OR expr2 is true.\n\n"

				"      arg1 OP arg2   Arithmetic tests.  OP is one of -eq, -ne,\n"
				"                     -lt, -le, -gt, or -ge.\n\n"

				"    Arithmetic binary operators return true if ARG1 is equal, not-equal,\n"
				"    less-than, less-than-or-equal, greater-than, or greater-than-or-equal\n"
				"    than ARG2.\n\n"

				"    See the bash manual page bash(1) for the handling of parameters (i.e.\n"
				"    missing parameters).\n\n"

				"    Exit Status:\n"
				"      Returns success if EXPR evaluates to true; fails if EXPR evaluates to\n"
				"      false or an invalid argument is given.\n";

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

// test y [, como test.c de bash: con 4 argumentos o menos, las reglas de POSIX según cuántos
// hay; con más, un descenso recursivo con -o, -a, ! y paréntesis, en ese orden de precedencia

#pragma region "State"

	typedef struct s_test {
		char		**argv;
		int			argc;
		int			pos;
		int			failed;				// error de sintaxis, ya avisado
		const char	*name;				// test o [, para los mensajes
	} t_test;

	// Un error termina la evaluación con 2. Lo que queda por evaluar devuelve falso sin mirar nada
	static int test_error(t_test *test, const char *message, const char *arg) {
		if (test->failed) return (0);
		if (arg)	error_print("%s: %s: %s", test->name, arg, message);
		else		error_print("%s: %s", test->name, message);
		test->failed = 1;
		return (0);
	}

	static int is_word(const char *arg, const char *word) {
		return (arg && !strcmp(arg, word));
	}

	// Avanza un argumento. Con needed, tiene que quedar alguno detrás
	static int advance(t_test *test, int needed) {
		test->pos++;
		if (needed && test->pos >= test->argc) return (test_error(test, "argument expected", NULL), 0);
		return (1);
	}

#pragma endregion

#pragma region "Operators"

	#pragma region "Unary"

		// -t puede ir sin argumento (vale -t 1) o con uno que no es un número, y entonces es falso
		// sin consumirlo. Los demás toman el argumento siguiente
		static int unary_operator(t_test *test) {
			const char	*op = test->argv[test->pos];
			long		number = 0;

			if (!condition_is_unary(op)) return (0);
			if (op[1] == 't') {
				test->pos++;
				if (test->pos >= test->argc)							return (condition_unary(op, "1"));
				if (!executor_number(test->argv[test->pos], &number))	return (0);
				test->pos++;
				return (condition_unary(op, test->argv[test->pos - 1]));
			}

			if (test->pos + 1 >= test->argc) return (test_error(test, "argument expected", NULL));
			test->pos += 2;
			return (condition_unary(op, test->argv[test->pos - 1]));
		}

	#pragma endregion

	#pragma region "Binary"

		// =~ no es un operador de test. < y > comparan byte a byte, como bash 5.2 incluso en modo
		// POSIX; en [[ ]] usan el orden del locale
		static int binary_operator(t_test *test) {
			const char	*left = test->argv[test->pos];
			const char	*op = test->argv[test->pos + 1];
			const char	*right = test->argv[test->pos + 2];

			if (!condition_is_binary(op)) return (test_error(test, "binary operator expected", op));

			test->pos += 3;
			int value = condition_binary(left, op, right, CONDITION_DEFAULT, test->name);
			if (value < 0) test->failed = 1;
			return (value > 0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Expression"

	static int test_or(t_test *test);

	#pragma region "Term"

		// ! término, ( expresión ), a op b, -op a o una cadena, que es cierta si no está vacía
		static int test_term(t_test *test) {
			char **argv = test->argv;

			if (test->failed) return (0);
			if (test->pos >= test->argc) return (test_error(test, "argument expected", NULL));

			if (is_word(argv[test->pos], "!")) {
				int negate = 0;
				while (test->pos < test->argc && is_word(argv[test->pos], "!")) {
					if (!advance(test, 1)) return (0);
					negate = !negate;
				}
				int value = test_term(test);
				if (negate) return (!value);
				return (value);
			}

			if (is_word(argv[test->pos], "(")) {
				// bash recursa sin tope y se cae; aquí la misma guarda de pila que la aritmética
				if (executor_stack_exhausted()) return (test_error(test, "expression recursion level exceeded", NULL));
				if (!advance(test, 1)) return (0);

				int value = test_or(test);
				if (test->failed) return (0);
				// Como bash, se mira el argumento y no la cuenta: con [, el ] del final es el que falta
				if (!argv[test->pos])					return (test_error(test, "`)' expected", NULL));
				if (!is_word(argv[test->pos], ")")) {
					error_print("%s: `)' expected, found %s", test->name, argv[test->pos]);
					test->failed = 1;
					return (0);
				}
				test->pos++;
				return (value);
			}

			if (test->pos + 3 <= test->argc && condition_is_binary(argv[test->pos + 1]))	return (binary_operator(test));
			if (test->pos + 2 <= test->argc && condition_is_unary(argv[test->pos]))		return (unary_operator(test));

			return (argv[test->pos++][0] != '\0');
		}

	#pragma endregion

	#pragma region "And Or"

		// a -a b -a c y a -o b -o c en un bucle: bash los evalúa todos, sin cortocircuito
		static int test_and(t_test *test) {
			int value = test_term(test);

			while (!test->failed && test->pos < test->argc && is_word(test->argv[test->pos], "-a")) {
				test->pos++;
				int next = test_term(test);
				value = (value && next);
			}
			return (value);
		}

		static int test_or(t_test *test) {
			int value = test_and(test);

			while (!test->failed && test->pos < test->argc && is_word(test->argv[test->pos], "-o")) {
				test->pos++;
				int next = test_and(test);
				value = (value || next);
			}
			return (value);
		}

		static int test_expression(t_test *test) {
			if (test->pos >= test->argc) return (test_error(test, "argument expected", NULL));
			return (test_or(test));
		}

	#pragma endregion

#pragma endregion

#pragma region "POSIX"

	#pragma region "Two"

		// ! a, o -op a
		static int two_arguments(t_test *test) {
			const char *first = test->argv[test->pos];

			if (is_word(first, "!"))		return (test->argv[test->pos + 1][0] == '\0');
			if (condition_is_unary(first))	return (unary_operator(test));
			return (test_error(test, "unary operator expected", first));
		}

	#pragma endregion

	#pragma region "Three"

		// a op b, a -a b, a -o b, ! x y, o ( a )
		static int three_arguments(t_test *test) {
			char	**argv = test->argv;
			int		pos = test->pos;
			int		value = 0;

			if (condition_is_binary(argv[pos + 1]))	return (binary_operator(test));
			if (is_word(argv[pos + 1], "-a"))		value = (argv[pos][0] && argv[pos + 2][0]);
			else if (is_word(argv[pos + 1], "-o"))	value = (argv[pos][0] || argv[pos + 2][0]);
			else if (is_word(argv[pos], "!")) {
				test->pos++;
				value = !two_arguments(test);
			}
			else if (is_word(argv[pos], "(") && is_word(argv[pos + 2], ")")) value = (argv[pos + 1][0] != '\0');
			else return (test_error(test, "binary operator expected", argv[pos + 1]));

			test->pos = test->argc;
			return (value);
		}

	#pragma endregion

	#pragma region "Count"

		// Según el número de argumentos, como posixtest de bash
		static int posix_test(t_test *test) {
			char	**argv = test->argv;
			int		value = 0;

			switch (test->argc - 1) {
				case 0:	break;
				case 1:	value = (argv[1][0] != '\0');		break;
				case 2:	value = two_arguments(test);		break;
				case 3:	return (three_arguments(test));
				case 4:
					if (is_word(argv[1], "!")) {
						test->pos++;
						return (!three_arguments(test));
					}
					if (is_word(argv[1], "(") && is_word(argv[4], ")")) {
						test->pos++;
						value = two_arguments(test);
						break;
					}
					return (test_expression(test));
				default:
					return (test_expression(test));
			}

			test->pos = test->argc;
			return (value);
		}

	#pragma endregion

#pragma endregion

#pragma region "Test"

	// 0 si la expresión se cumple, 1 si no y 2 si es un error. [ necesita un ] al final
	int bt_test(int argc, char **argv) {
		t_test test = { .argv = argv, .argc = argc, .pos = 1, .name = argv[0] };

		if (is_word(argv[0], "[")) {
			test.argc = --argc;
			if (!is_word(argv[argc], "]")) return (test_error(&test, "missing `]'", NULL), 2);
		}
		if (test.argc < 2) return (1);

		int value = posix_test(&test);
		if (!test.failed && test.pos != test.argc) {
			if (test.argv[test.pos][0] == '-')	error_print("%s: syntax error: `%s' unexpected", test.name, test.argv[test.pos]);
			else								error_print("%s: too many arguments", test.name);
			test.failed = 1;
		}

		if (test.failed) return (2);
		return (!value);
	}

#pragma endregion
