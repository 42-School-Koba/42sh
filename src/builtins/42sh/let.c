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
				"\n"
				"Evaluate each ARG as an arithmetic expression.  Evaluation is done in\n"
				"fixed-width integers with no check for overflow, though division by 0\n"
				"is trapped and flagged as an error.  The following list of operators is\n"
				"grouped into levels of equal-precedence operators.  The levels are listed\n"
				"in order of decreasing precedence.\n"
				"\n"
				"\tid++, id--\tvariable post-increment, post-decrement\n"
				"\t++id, --id\tvariable pre-increment, pre-decrement\n"
				"\t-, +\t\tunary minus, plus\n"
				"\t!, ~\t\tlogical and bitwise negation\n"
				"\t**\t\texponentiation\n"
				"\t*, /, %\t\tmultiplication, division, remainder\n"
				"\t+, -\t\taddition, subtraction\n"
				"\t<<, >>\t\tleft and right bitwise shifts\n"
				"\t<=, >=, <, >\tcomparison\n"
				"\t==, !=\t\tequality, inequality\n"
				"\t&\t\tbitwise AND\n"
				"\t^\t\tbitwise XOR\n"
				"\t|\t\tbitwise OR\n"
				"\t&&\t\tlogical AND\n"
				"\t||\t\tlogical OR\n"
				"\texpr ? expr : expr\n"
				"\t\t\tconditional operator\n"
				"\t=, *=, /=, %=,\n"
				"\t+=, -=, <<=, >>=,\n"
				"\t&=, ^=, |=\tassignment\n"
				"\n"
				"Shell variables are allowed as operands.  The name of the variable\n"
				"is replaced by its value (coerced to a fixed-width integer) within\n"
				"an expression.  The variable need not have its integer attribute\n"
				"turned on to be used in an expression.\n"
				"\n"
				"Operators are evaluated in order of precedence.  Sub-expressions in\n"
				"parentheses are evaluated first and may override the precedence\n"
				"rules above.\n"
				"\n"
				"Exit Status:\n"
				"If the last ARG evaluates to 0, let returns 1; let returns 0 otherwise.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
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
