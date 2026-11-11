#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_help_help(int format, int no_print) {
			char *name = "help";
			char *syntax = "help [-dms] [pattern ...]";
			char *description = "Display information about builtin commands.";
			char *msg =
				"    Displays brief summaries of builtin commands.  If PATTERN is\n"
				"    specified, gives detailed help on all commands matching PATTERN,\n"
				"    otherwise the list of help topics is printed.\n\n"

				"    Options:\n"
				"      -d        output short description for each topic\n"
				"      -m        display usage in pseudo-manpage format\n"
				"      -s        output only a short usage synopsis for each topic matching\n"
				"                PATTERN\n\n"

				"    Arguments:\n"
				"      PATTERN   Pattern specifying a help topic\n\n"

				"    Exit Status:\n"
				"      Returns success unless PATTERN is not found or an invalid option is given.\n";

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
				"help 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Help"

	int bt_help(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "dms", NULL, long_opts, "help [-dms] [pattern ...]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_help_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());


		int ret = 0;

		if (!result->argc) {
			print(STDOUT_FILENO, "main\n", P_RESET_PRINT);
		}

		if (result->argv) {
			int add_newline = 0;
			print(STDOUT_FILENO, NULL, P_RESET);
			print(STDERR_FILENO, NULL, P_RESET);
			for (int i = 0; i < result->argc; ++i) {
				t_builtin *builtin = builtin_find(result->argv[i]);
				if (builtin) {
					if		(has_option(result, 'd', 0))	builtin->help(HELP_DESCRIPTION, 1);
					else if	(has_option(result, 'm', 0)) {
						if (add_newline) print(STDOUT_FILENO, "\n", P_JOIN);
						builtin->help(HELP_MANPAGE, 1);
					} else if	(has_option(result, 's', 0))	builtin->help(HELP_SYNTAX, 1);
					else {
						if (add_newline) print(STDOUT_FILENO, "\n", P_JOIN);
						builtin->help(HELP_NORMAL, 1);
					}
					add_newline = 1;
				} else {
					print(STDERR_FILENO, error_prefix(),                                                                            P_JOIN);
					print(STDERR_FILENO, ft_strjoin_sep(": help: no help topics match `", result->argv[i], "'.",  J_FREE_NONE), P_FREE_JOIN);
					print(STDERR_FILENO, ft_strjoin_sep("  Try `help help' or `man -k ", result->argv[i], "'.\n", J_FREE_NONE), P_FREE_JOIN);
				}
			}
			print(STDOUT_FILENO, NULL, P_PRINT);
			print(STDERR_FILENO, NULL, P_PRINT);
		}

		return (free_options(result), builtin_write_check("help", ret));
	}

#pragma endregion

// 42sh (16) + 2 alias
//
// banner
// builtin
// declare, typeset
// dirs
// disown
// enable
// help
// history
// let
// local
// logout
// mapfile, readarray
// popd
// pushd
// shopt
// suspend

// Regular (22) + 1 alias
//
// alias
// bg
// cd
// command
// echo
// false
// fc
// fg
// getopts
// hash
// jobs
// kill
// printf
// pwd
// read
// test, [
// true
// type
// ulimit
// umask
// unalias
// wait

// Special (15) + 1 alias
//
// break
// continue
// ., source
// :
// eval
// exec
// exit
// export
// readonly
// return
// set
// shift
// times
// trap
// unset

//	Total: 53 + 4 alias

// Not Implemented
//
// bind
// caller
// compgen
// complete
// compopt
