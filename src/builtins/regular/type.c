/* ************************************************************************** */
/*                                                                            */
/*                                                        :::      ::::::::   */
/*   type.c                                             :+:      :+:    :+:   */
/*                                                    +:+ +:+         +:+     */
/*   By: vzurera- <vzurera-@student.42malaga.com    +#+  +:+       +#+        */
/*                                                +#+#+#+#+#+   +#+           */
/*   Created: 2024/12/16 12:12:32 by vzurera-          #+#    #+#             */
/*   Updated: 2026/06/02 00:16:54 by vzurera-         ###   ########.fr       */
/*                                                                            */
/* ************************************************************************** */

#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_type_help(int format, int no_print) {
			char *name = "type";
			char *syntax = "type [-afptP] name [name ...]";
			char *description = "Display information about command type.";
			char *msg =
			"    For each NAME, indicate how it would be interpreted if used as a\n"
			"    command name.\n\n"

			"    Options:\n"
			"      -a        display all locations containing an executable named NAME;\n"
			"                includes aliases, builtins, and functions, if and only if\n"
			"                the `-p' option is not also used\n"
			"      -f        suppress shell function lookup\n"
			"      -P        force a PATH search for each NAME, even if it is an alias,\n"
			"                builtin, or function, and returns the name of the disk file\n"
			"                that would be executed\n"
			"      -p        returns either the name of the disk file that would be executed,\n"
			"                or nothing if `type -t NAME' would not return `file'\n"
			"      -t        output a single word which is one of `alias', `keyword',\n"
			"                `function', `builtin', `file' or `', if NAME is an alias,\n"
			"                shell reserved word, shell function, shell builtin, disk file,\n"
			"                or not found, respectively\n\n"

			"    Arguments:\n"
			"      NAME      Command name to be interpreted.\n\n"

			"    Exit Status:\n"
			"      Returns success if all of the NAMEs are found; fails if any are not found.\n";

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

		int version() {
			char *msg =
				"type 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Check"

	#pragma region "Alias"

		int check_alias(char *arg, char *opts) {
			if (!arg) return (0);

			if (!strchr(opts, 'P') && strchr(opts, 't') && alias_get(arg)) {
				print(STDOUT_FILENO, "alias\n", P_JOIN);
				return (1);
			} if (!strchr(opts, 'p') && !strchr(opts, 'P')) {
				t_alias *alias = alias_get(arg);
				if (alias) {
					if (!strchr(opts, 't')) {
						print(STDOUT_FILENO, alias->name, P_JOIN);
						print(STDOUT_FILENO, ft_strjoin_sep(" is aliased to `", alias->value, "'\n", J_FREE_NONE), P_FREE_JOIN);
					}
					return (1);
				}
			}

			return (0);
		}

	#pragma endregion

	#pragma region "Builtin"

		int check_builtin(char *arg, char *opts) {
			if (!arg) return (0);

			if ((!opts || !*opts || !strcmp(opts, "t")) && alias_get(arg)) return (0);

			if (!strchr(opts, 'P') && strchr(opts, 't') && builtin_isactive(arg)) {
				print(STDOUT_FILENO, "builtin\n", P_JOIN);
				return (1);
			} else if (!strchr(opts, 'p') && !strchr(opts, 'P')) {
				t_builtin *builtin = builtin_find(arg);
				if (builtin && !builtin->disabled) {
					if (!strchr(opts, 't')) {
						print(STDOUT_FILENO, builtin->name, P_JOIN);
						print(STDOUT_FILENO, " is a shell builtin\n", P_JOIN);
					}
					return (1);
				}
			}

			return (0);
		}

	#pragma endregion

	#pragma region "Function"

		int check_function(char *arg, char *opts) {
			if (!arg) return (0);
			
			if ((!opts || !*opts || !strcmp(opts, "t")) && (alias_get(arg) || builtin_isactive(arg))) return (0);

			// if (!strchr(opts, 'P') && strchr(opts, 't') && builtin_isactive(arg)) {
			// 	print(STDOUT_FILENO, "builtin\n", P_JOIN);
			// 	return (1);
			// } else if (!strchr(opts, 'p') && !strchr(opts, 'P')) {
			// 	t_builtin *builtin = builtin_find(arg);
			// 	if (builtin && !builtin->disabled) {
			// 		if (!strchr(opts, 't')) {
			// 			print(STDOUT_FILENO, builtin->name, P_JOIN);
			// 			print(STDOUT_FILENO, " is a shell builtin\n", P_JOIN);
			// 		}
			// 		return (1);
			// 	}
			// }

			return (0);
		}

	#pragma endregion

	#pragma region "Command"

		int check_command(char *arg, char *opts, int is_command) {
			if (!arg) return (0);

			if (!opts || !*opts) {
				if (alias_get(arg) || builtin_isactive(arg)) return (0);
				t_hash *hash = hash_find(arg, 0);
				if (hash) {
					if (access(hash->path, F_OK) != -1) {
						print(STDOUT_FILENO, hash->name, P_JOIN);
						print(STDOUT_FILENO, ft_strjoin_sep(" is hashed (", hash->path, ")\n", J_FREE_NONE), P_FREE_JOIN);
						return (1);
					}
				}

				char *path = path_find_first(arg, NULL);
				if (path) {
					print(STDOUT_FILENO, arg, P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep(" is ", path, "\n", J_FREE_NONE), P_FREE_JOIN);
					return (free(path), 1);
				}

				if (is_command)	print(STDERR_FILENO, ft_strjoin_sep("command: ", arg, ": not found\n", J_FREE_NONE), P_FREE_JOIN);
				else			print(STDERR_FILENO, ft_strjoin_sep("type: ", arg, ": not found\n", J_FREE_NONE), P_FREE_JOIN);
				return (free(path), 0);
			}

			if (!strchr(opts, 'P') && !strchr(opts, 'a') && (alias_get(arg) || builtin_isactive(arg))) return (0);

			char **paths = path_find_all(arg, NULL);
			if ((!paths || !*paths) && strchr(opts, 'a')) return (array_free(paths), 0);
			for (int i = 0; paths && paths[i]; ++i) {
				if (!strchr(opts, 'a') && i > 0) break;

				if (strchr(opts, 't'))
					print(STDOUT_FILENO, "file\n", P_JOIN);
				else if (strchr(opts, 'P') || strchr(opts, 'p'))
					print(STDOUT_FILENO, ft_strjoin(paths[i], "\n", J_FREE_NONE), P_FREE_JOIN);
				else if (strchr(opts, 'a')) {
					print(STDOUT_FILENO, arg, P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep(" is ", paths[i], "\n", J_FREE_NONE), P_FREE_JOIN);
				}
			}

			if ((!paths || !*paths) && (!opts || !*opts)) {
				print(STDERR_FILENO, ft_strjoin_sep("type: ", arg, ": not found\n", J_FREE_NONE), P_FREE_JOIN);
				return (array_free(paths), 0);
			}

			return (array_free(paths), 1);
		}

	#pragma endregion

#pragma endregion

#pragma region "Type"

	int bt_type(int argc, char **argv) {
		(void) argc;
		(void) argv;
		// t_long_option long_opts[] = {
		// 	{"help",	NO_ARGUMENT, 0},
		// 	{"version",	NO_ARGUMENT, 0},
		// 	{NULL, 0, 0}
		// };

		// t_parse_result *result = parse_options(argc, argv, "dms", NULL, long_opts, "help [-dms] [pattern ...]", IGNORE_OFF);
		// if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID) ? 2 : 1);

		// if (find_long_option(result, "help"))		return (free_options(result), bt_type_help(HELP_NORMAL, 0));
		// if (find_long_option(result, "version"))	return (free_options(result), version());


		// int ret = 0;

		// print(STDOUT_FILENO, NULL, P_RESET);
		// print(STDERR_FILENO, NULL, P_RESET);

		// for (int i = 0; i < result->argc; ++i) {
		// 		int tmp_result = 0;
		// 		tmp_result += check_alias(result, result->argv[i]);
		// 		tmp_result += check_builtin(result, result->argv[i]);
		// 		tmp_result += check_function(result, result->argv[i]);
		// 		tmp_result += check_command(result, result->argv[i]);
		// 		if (is_command) {
		// 			if (!tmp_result && result == 0) result = 1;
		// 			if (tmp_result) result = 2;
		// 		} else if (!tmp_result) result = 1;

		// 		if (!tmp_result && strchr(opts->valid, 'a'))
		// 			print(STDERR_FILENO, ft_strjoin_sep("type: ", opts->args->value, ": not found\n", 0), P_FREE_JOIN);
		// 	}
		// }
		

		// print(STDOUT_FILENO, NULL, P_PRINT);
		// print(STDERR_FILENO, NULL, P_PRINT);

		// if (result == 2) result = 0;

		// return (free_options(result), ret);

		return (0);
	}

#pragma endregion

#pragma region "Information"

	//	-P				No buscar alias, builtins ni funciones, solo en $PATH y devuelve solo la primera ocurrencia o nada

	//	-a				Muestra el tipo:							(muestra todo, echo, por ejemplo muestra que es un builtin y las rutas)	(Si se indica -p y si es un alias, builtin o funcion devuelve nada)
	//		alias		[alias] is aliased to `[value]'
	//		builtin		[builtin] is a shell builtin
	//		cmd			[cmd] is [cmd path]							(muestra todas las rutas donde se encuentre, no solo la primera)
	//		no_valid	42sh: type: [cmd]: not found

	//	-f				No buscar funciones							(solo válido para no_opts y -a)
	//	-p				Devuelve solo la primera ocurrencia o nada	(si es un alias, builtin o funcion devuelve nada)

	//	-t				Indica el tipo de archivo					(si se junta con otras opciones, por cada linea se muestra solo el valor de -t ignorando las otra opcion)
	//		alias		alias
	//		builtin		builtin
	//		cmd			file
	//		no_valid	NOTHING

	//	no opts
	//		alias		[alias] is aliased to `[value]'
	//		builtin		[builtin] is a shell builtin
	//		cmd			[cmd] is hashed ([cmd path]) or [cmd] is [cmd path]
	//		no_valid	42sh: type: [cmd]: not found

	//	Exit Status:
	//		failure if COMMAND is not found

#pragma endregion
