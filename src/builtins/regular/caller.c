#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "executor/function.h"

	#include <stdio.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_caller_help(int format, int no_print) {
			char *name = "caller";
			char *syntax = "caller [expr]";
			char *description = "Return the context of the current subroutine call.";
			char *msg =
				"    Without EXPR, returns \"$line $filename\".  With EXPR, returns\n"
				"    \"$line $subroutine $filename\"; this extra information can be used to\n"
				"    provide a stack trace.\n\n"

				"    The value of EXPR indicates how many call frames to go back before the\n"
				"    current one; the top frame is frame 0.\n\n"

				"    Exit Status:\n"
				"    Returns 0 unless the shell is not executing a shell function or EXPR\n"
				"    is invalid.\n";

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
				"caller 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Caller"

	// Como caller_builtin de bash: lee la pila de llamadas (BASH_LINENO, FUNCNAME y BASH_SOURCE).
	// Sin argumento, "línea fichero" de quien llamó; con N, "línea función fichero" del marco N
	int bt_caller(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "", NULL, long_opts, "caller [expr]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_caller_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		if (function_stack_count("BASH_LINENO") <= 0 || function_stack_count("BASH_SOURCE") <= 0) return (free_options(result), 1);

		if (!result->argc) {
			const char *line = function_stack_get("BASH_LINENO", 0);
			char *lineno = (line) ? ft_strdup(line) : NULL;
			const char *source = function_stack_get("BASH_SOURCE", 1);
			printf("%s %s\n", (lineno) ? lineno : "NULL", (source) ? source : "NULL");
			free(lineno);
			free_options(result);
			return (builtin_write_check("caller", 0));
		}

		const char	*arg = result->argv[0];
		char		*end = NULL;
		errno = 0;
		long		frame = strtol(arg, &end, 10);
		while (end && isspace((unsigned char)*end)) end++;
		if (!*arg || !end || *end || errno || frame < 0 || frame > INT_MAX - 1) {
			error_print("caller: %s: invalid number", arg);
			dprintf(STDERR_FILENO, "caller: usage: caller [expr]\n");
			return (free_options(result), 2);
		}
		free_options(result);

		// BASH_LINENO se escribe en un búfer estático: se copia antes de leer los otros
		const char *line = function_stack_get("BASH_LINENO", (int)frame);
		char *lineno = (line) ? ft_strdup(line) : NULL;
		const char *name = function_stack_get("FUNCNAME", (int)frame + 1);
		const char *source = function_stack_get("BASH_SOURCE", (int)frame + 1);
		if (!lineno || !name || !source) return (free(lineno), 1);

		printf("%s %s %s\n", lineno, name, source);
		free(lineno);
		return (builtin_write_check("caller", 0));
	}

#pragma endregion
