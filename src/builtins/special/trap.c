#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "terminal/terminal.h"
	#include "internal/trap.h"

	#include <stdio.h>
	#include <string.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_trap_help(int format, int no_print) {
			char *name = "trap";
			char *syntax = "trap [-lp] [[arg] signal_spec ...]";
			char *description = "Trap signals and other events.";
			char *msg =
				"    Defines and activates handlers to be run when the shell receives signals\n"
				"    or other conditions.\n\n"

				"    ARG is a command to be read and executed when the shell receives the\n"
				"    signal(s) SIGNAL_SPEC.  If ARG is absent (and a single SIGNAL_SPEC\n"
				"    is supplied) or `-', each specified signal is reset to its original\n"
				"    value.  If ARG is the null string each SIGNAL_SPEC is ignored by the\n"
				"    shell and by the commands it invokes.\n\n"

				"    If a SIGNAL_SPEC is EXIT (0) ARG is executed on exit from the shell.  If\n"
				"    a SIGNAL_SPEC is DEBUG, ARG is executed before every simple command.  If\n"
				"    a SIGNAL_SPEC is RETURN, ARG is executed each time a shell function or a\n"
				"    script run by the . or source builtins finishes executing.  A SIGNAL_SPEC\n"
				"    of ERR means to execute ARG each time a command's failure would cause the\n"
				"    shell to exit when the -e option is enabled.\n\n"

				"    If no arguments are supplied, trap prints the list of commands associated\n"
				"    with each signal.\n"
				"\n"
				"    Options:\n"
				"      -l        print a list of signal names and their corresponding numbers\n"
				"      -p        display the trap commands associated with each SIGNAL_SPEC\n"
				"\n"
				"    Each SIGNAL_SPEC is either a signal name in <signal.h> or a signal number.\n"
				"    Signal names are case insensitive and the SIG prefix is optional.  A\n"
				"    signal may be sent to the shell with \"kill -signal $$\".\n\n"

				"    Exit Status:\n"
				"      Returns success unless a SIGSPEC is invalid or an invalid option is given.\n";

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
				"trap 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Trap"

	#pragma region "Print"

		// trap y trap -p: las trampas puestas, en el orden de bash (EXIT, las señales, DEBUG,
		// ERR y RETURN), o las pedidas
		static int print_traps(int argc, char **argv) {
			if (!argc) {
				for (int index = 0; index < TRAP_COUNT; ++index) trap_print(index);
				return (0);
			}

			int exit_code = 0;
			for (int i = 0; i < argc; ++i) {
				int index = trap_index(argv[i]);
				if (index < 0) {
					error_print("trap: %s: invalid signal specification", argv[i]);
					exit_code = 1;
					continue;
				}
				trap_print(index);
			}
			return (exit_code);
		}

	#pragma endregion

	#pragma region "Set"

		// trap orden señal...: '' ignora, - restaura la acción por defecto. Como en POSIX, si la
		// orden es un número, todo son señales que se restauran
		static int set_traps(int argc, char **argv) {
			const char	*command = argv[0];
			int			first = 1;

			if (ft_isdigit_s(command)) {
				command = NULL;
				first = 0;
			} else if (!strcmp(command, "-")) {
				command = NULL;
			}

			int exit_code = 0;
			for (int i = first; i < argc; ++i) {
				int index = trap_index(argv[i]);
				if (index < 0) {
					error_print("trap: %s: invalid signal specification", argv[i]);
					exit_code = 1;
					continue;
				}
				trap_set(index, command);
			}
			return (exit_code);
		}

	#pragma endregion

	int bt_trap(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "lp", NULL, long_opts, "trap [-lp] [[arg] signal_spec ...]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_trap_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		int exit_code = 0;
		if (has_option(result, 'l', 0)) {
			signal_list(STDOUT_FILENO);
		} else if (has_option(result, 'p', 0) || !result->argc) {
			exit_code = print_traps(result->argc, result->argv);
		} else if (result->argc == 1) {
			// Una sola palabra: si es una señal, se restaura; si no, falta la señal
			int index = trap_index(result->argv[0]);
			if (index >= 0) {
				trap_set(index, NULL);
			} else {
				dprintf(STDERR_FILENO, "trap: usage: trap [-lp] [[arg] signal_spec ...]\n");
				shell.builtin_failed = 1;
				exit_code = 2;
			}
		} else {
			exit_code = set_traps(result->argc, result->argv);
		}

		return (free_options(result), builtin_write_check("trap", exit_code));
	}

#pragma endregion
