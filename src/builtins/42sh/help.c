#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "parser/lexer.h"
	#include "expansion/pattern.h"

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

	#pragma region "List"

		static int compare_builtins(const void *a, const void *b) {
			return (strcmp((*(t_builtin *const *)a)->name, (*(t_builtin *const *)b)->name));
		}

		// Todos los builtins, ordenados por nombre como la tabla de bash. count recibe cuántos
		static t_builtin **builtins_sorted(int *count) {
			*count = 0;
			for (unsigned int index = 0; index < HASH_SIZE; index++)
				for (t_builtin *builtin = shell.builtin[index]; builtin; builtin = builtin->next)
					if (builtin->name) (*count)++;

			t_builtin	**list = calloc((size_t)*count + 1, sizeof(t_builtin *));
			int			i = 0;
			for (unsigned int index = 0; index < HASH_SIZE; index++)
				for (t_builtin *builtin = shell.builtin[index]; builtin; builtin = builtin->next)
					if (builtin->name) list[i++] = builtin;
			qsort(list, (size_t)*count, sizeof(t_builtin *), compare_builtins);
			return (list);
		}

		// La sintaxis de un builtin, la que escribe help -s sin el nombre delante
		static char *builtin_syntax(t_builtin *builtin) {
			print(STDOUT_FILENO, NULL, P_RESET);
			builtin->help(HELP_SYNTAX, 1);

			char	*line = print_take(STDOUT_FILENO);
			if (!line) return (ft_strdup(""));
			size_t	skip = strlen(builtin->name) + 2;
			if (strncmp(line, builtin->name, skip - 2) || strncmp(line + skip - 2, ": ", 2)) skip = 0;
			char	*syntax = ft_strdup(line + skip);
			free(line);
			size_t	len = strlen(syntax);
			if (len && syntax[len - 1] == '\n') syntax[len - 1] = '\0';
			return (syntax);
		}

		// Una columna, como dispcolumn de bash: un asterisco si está deshabilitado y la sintaxis
		// cortada con > a la anchura
		static void append_column(t_text *out, t_builtin *builtin, int width) {
			char	*syntax = builtin_syntax(builtin);
			size_t	room = (size_t)width;
			size_t	len = strlen(syntax);

			text_append_char(out, ' ');
			if (builtin->disabled) out->value[out->len - 1] = '*';
			// Como el strncpy de bash: con len de room - 3 o más, también sale el >
			if (len + 3 >= room) {
				text_append(out, syntax, room - 3);
				text_append_char(out, '>');
			} else text_append(out, syntax, len);
			free(syntax);
		}

		// help sin argumentos, como show_builtin_command_help de bash: dos columnas con la mitad
		// de COLUMNS cada una
		static int show_list(void) {
			t_text out = {0};
			const char *header =
				PROYECTNAME ", version " VERSION "\n"
				"These shell commands are defined internally.  Type `help' to see this list.\n"
				"Type `help name' to find out more about the function `name'.\n"
				"Use `man -k' or `info' to find out more about commands not in this list.\n"
				"\n"
				"A star (*) next to a name means that the command is disabled.\n"
				"\n";
			text_append(&out, header, strlen(header));

			long		columns = 80;
			const char	*value = variable_scalar_get(shell.env, "COLUMNS");
			if (value && *value && ft_isdigit_s(value) && atol(value) > 0) columns = atol(value);
			int width = (int)(columns / 2);
			if (width > 128) width = 128;
			if (width <= 3) width = 40;

			int			count = 0;
			t_builtin	**list = builtins_sorted(&count);
			int			height = (count + 1) / 2;
			for (int i = 0; i < height; ++i) {
				size_t line_start = out.len;
				append_column(&out, list[i], width);
				if ((i << 1) >= count || i + height >= count) {
					text_append_char(&out, '\n');
					continue;
				}
				while ((int)(out.len - line_start) < width) text_append_char(&out, ' ');
				append_column(&out, list[i + height], width - 1);
				text_append_char(&out, '\n');
			}
			free(list);

			print(STDOUT_FILENO, out.value, P_RESET_PRINT);
			text_free(&out);
			return (builtin_write_check("help", 0));
		}

	#pragma endregion

	#pragma region "Topics"

		static void show_topic(t_builtin *builtin, int description, int manpage, int syntax) {
			if (description)	builtin->help(HELP_DESCRIPTION, 1);
			else if (manpage)	builtin->help(HELP_MANPAGE, 1);
			else if (syntax)	builtin->help(HELP_SYNTAX, 1);
			else				builtin->help(HELP_NORMAL, 1);
		}

		// Como help_builtin de bash: cada palabra es un nombre o un patrón, y si no coincide con
		// ninguno, el principio de un nombre (help ec es echo)
		static int show_topics(char **words, int count, int description, int manpage, int syntax) {
			int			builtins = 0;
			t_builtin	**list = builtins_sorted(&builtins);
			int			found = 0;
			int			flags = PATTERN_DEFAULT;
			if (shell.options.extglob) flags = PATTERN_EXTGLOB;

			print(STDOUT_FILENO, NULL, P_RESET);
			// La cabecera sale también con @(...), aunque sin extglob no sea un patrón, como bash
			if (pattern_has_magic(words[0], 1)) {
				if (count > 1)	print(STDOUT_FILENO, "Shell commands matching keywords `", P_JOIN);
				else			print(STDOUT_FILENO, "Shell commands matching keyword `", P_JOIN);
				for (int i = 0; i < count; ++i) {
					if (i) print(STDOUT_FILENO, ", ", P_JOIN);
					print(STDOUT_FILENO, words[i], P_JOIN);
				}
				print(STDOUT_FILENO, "'\n\n", P_JOIN);
			}

			for (int i = 0; i < count; ++i) {
				size_t len = strlen(words[i]);
				for (int pass = 1, this_found = 0; pass < 3 && !this_found; ++pass) {
					for (int j = 0; j < builtins; ++j) {
						const char *name = list[j]->name;
						int matches = !strncmp(words[i], name, len);
						if (pass == 1) matches = (!strcmp(words[i], name) || pattern_match(words[i], name, flags));
						if (!matches) continue;
						this_found = 1;
						found++;
						show_topic(list[j], description, manpage, syntax);
					}
				}
			}
			free(list);
			print(STDOUT_FILENO, NULL, P_PRINT);

			if (!found) {
				const char *last = words[count - 1];
				error_print("help: no help topics match `%s'.  Try `help help' or `man -k %s' or `info %s'.", last, last, last);
				return (1);
			}
			return (builtin_write_check("help", 0));
		}

	#pragma endregion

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

		int status = 0;
		if (!result->argc)	status = show_list();
		else				status = show_topics(result->argv, result->argc, has_option(result, 'd', 0), has_option(result, 'm', 0), has_option(result, 's', 0));
		return (free_options(result), status);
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
