#pragma region "Includes"

	#include "expansion/expansion.h"
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

	#include <string.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_let_help(int format, int no_print) {
			char *name = "let";
			char *syntax = "let arg [arg ...]";
			char *description = "Evaluate arithmetic expressions.";
			char *msg =
				"    Evaluate each ARG as an arithmetic expression.  Evaluation is done in\n"
				"    fixed-width integers with no check for overflow, though division by 0\n"
				"    is trapped and flagged as an error.  The following list of operators is\n"
				"    grouped into levels of equal-precedence operators.  The levels are listed\n"
				"    in order of decreasing precedence.\n\n"

				"        id++, id--      variable post-increment, post-decrement\n"
				"        ++id, --id      variable pre-increment, pre-decrement\n"
				"        -, +            unary minus, plus\n"
				"        !, ~            logical and bitwise negation\n"
				"        **              exponentiation\n"
				"        *, /, %         multiplication, division, remainder\n"
				"        +, -            addition, subtraction\n"
				"        <<, >>          left and right bitwise shifts\n"
				"        <=, >=, <, >    comparison\n"
				"        ==, !=          equality, inequality\n"
				"        &               bitwise AND\n"
				"        ^               bitwise XOR\n"
				"        |               bitwise OR\n"
				"        &&              logical AND\n"
				"        ||              logical OR\n"
				"        expr ? expr : expr\n"
				"                        conditional operator\n"
				"        =, *=, /=, %=,\n"
				"        +=, -=, <<=, >>=,\n"
				"        &=, ^=, |=      assignment\n\n"

				"    Shell variables are allowed as operands.  The name of the variable\n"
				"    is replaced by its value (coerced to a fixed-width integer) within\n"
				"    an expression.  The variable need not have its integer attribute\n"
				"    turned on to be used in an expression.\n\n"

				"    Operators are evaluated in order of precedence.  Sub-expressions in\n"
				"    parentheses are evaluated first and may override the precedence\n"
				"    rules above.\n\n"

				"    Exit Status:\n"
				"      If the last ARG evaluates to 0, let returns 1; let returns 0 otherwise.\n";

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
				"let 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Let"

	// Cada argumento es una expresión. Devuelve 1 si la última vale 0 o si una falla, que
	// termina ahí. Como bash, no tiene opciones: solo se salta un -- delante, así let -1 vale
	int bt_let(int argc, char **argv) {
		int first = 1;

		if (argc > 1 && !strcmp(argv[1], "--help"))		return (bt_let_help(HELP_NORMAL, 0));
		if (argc > 1 && !strcmp(argv[1], "--version"))	return (version());
		if (argc > 1 && !strcmp(argv[1], "--")) first = 2;
		if (first >= argc) {
			error_print("let: expression expected");
			return (1);
		}

		long value = 0;
		for (int i = first; i < argc; ++i)
			if (arith_evaluate(argv[i], "let", &value)) return (arith_status());
		return (value == 0);
	}

#pragma endregion
