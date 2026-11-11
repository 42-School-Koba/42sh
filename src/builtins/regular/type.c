#pragma region "Includes"

	#include "executor/executor.h"
	#include "parser/lexer.h"
	#include "internal/shell.h"
	#include "executor/function.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

	#include <stdio.h>
	#include <sys/stat.h>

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

#pragma region "Describe"

	#pragma region "Output"

		// Lo que se escribe de cada coincidencia según el formato: -t, la descripción, la forma
		// reutilizable de command -v o solo la ruta
		static void describe_print(int flags, const char *type, const char *description, const char *reusable) {
			if (flags & DESCRIBE_TYPE)					printf("%s\n", type);
			else if (flags & DESCRIBE_SHORT)			printf("%s\n", description);
			else if (flags & DESCRIBE_REUSABLE)			printf("%s\n", reusable);
		}

	#pragma endregion

	#pragma region "Executable"

		static int is_executable(const char *path) {
			struct stat info;

			if (stat(path, &info) || S_ISDIR(info.st_mode)) return (0);
			return (!access(path, X_OK));
		}

	#pragma endregion

	#pragma region "Absolute"

		// command -v y -V muestran las rutas relativas desde la raíz, sin el ./ del principio
		static char *absolute_path(const char *path, int flags) {
			if (!(flags & DESCRIBE_ABSPATH) || path[0] == '/' || !shell.dirs.cwd) return (ft_strdup(path));

			while (path[0] == '.' && path[1] == '/') path += 2;
			if (!strcmp(shell.dirs.cwd, "/")) return (ft_strjoin("/", path, J_FREE_NONE));
			return (ft_strjoin_sep(shell.dirs.cwd, "/", path, J_FREE_NONE));
		}

	#pragma endregion

	#pragma region "File"

		static void describe_file(const char *name, const char *path, int flags) {
			char *description = ft_strjoin_sep(name, " is ", path, J_FREE_NONE);

			if (flags & DESCRIBE_PATH_ONLY)	printf("%s\n", path);
			else							describe_print(flags, "file", description, path);
			free(description);
		}

	#pragma endregion

	#pragma region "Alias"

		// Entre comillas simples, con cada ' como '\'', igual que sh_single_quote de bash
		static char *single_quote(const char *value) {
			t_text out = {0};

			text_append_char(&out, '\'');
			for (size_t i = 0; value[i]; ++i) {
				if (value[i] == '\'')	text_append(&out, "'\\''", 4);
				else					text_append_char(&out, value[i]);
			}
			text_append_char(&out, '\'');
			return (text_take(&out));
		}

		static int describe_alias(const char *name, int flags) {
			if ((flags & DESCRIBE_FORCE_PATH) || !shell.options.expand_aliases) return (0);

			t_alias *alias = alias_get(name);
			if (!alias) return (0);

			char *description = ft_strjoin_sep(name, " is aliased to `", alias->value, J_FREE_NONE);
			char *quoted = single_quote(alias->value);
			char *reusable = ft_strjoin_sep("alias ", name, "=", J_FREE_NONE);

			description = ft_strjoin(description, "'", J_FREE_VAL_1);
			reusable = ft_strjoin(reusable, quoted, J_FREE_VAL_1);
			describe_print(flags, "alias", description, reusable);
			free(description);
			free(quoted);
			free(reusable);
			return (1);
		}

	#pragma endregion

	#pragma region "Keyword"

		static int describe_keyword(const char *name, int flags) {
			if ((flags & DESCRIBE_FORCE_PATH) || !lex_is_reserved(name)) return (0);

			char *description = ft_strjoin(name, " is a shell keyword", J_FREE_NONE);
			describe_print(flags, "keyword", description, name);
			free(description);
			return (1);
		}

	#pragma endregion

	#pragma region "Function"

		// type la escribe entera; command -v solo da el nombre
		static int describe_function(const char *name, int flags) {
			if (flags & (DESCRIBE_FORCE_PATH | DESCRIBE_NO_FUNCS)) return (0);

			t_function *function = function_find(name);
			if (!function) return (0);

			if (flags & DESCRIBE_SHORT) {
				char *text = function_text(name, function->body);
				printf("%s is a function\n%s\n", name, (text) ? text : "");
				free(text);
				return (1);
			}
			describe_print(flags, "function", NULL, name);
			return (1);
		}

	#pragma endregion

	#pragma region "Builtin"

		static int describe_builtin(const char *name, int flags) {
			if (flags & DESCRIBE_FORCE_PATH) return (0);

			t_builtin *builtin = builtin_find(name);
			if (!builtin || builtin->disabled) return (0);

			const char *kind = " is a shell builtin";
			if (shell.options.posix && builtin->special) kind = " is a special shell builtin";

			char *description = ft_strjoin(name, kind, J_FREE_NONE);
			describe_print(flags, "builtin", description, name);
			free(description);
			return (1);
		}

	#pragma endregion

	#pragma region "Path"

		// Las coincidencias en el PATH. Sin -a, la primera (como al ejecutar). Con -a, todos los
		// ejecutables, en orden
		static int describe_path(const char *name, int flags) {
			const char	*path_value = variable_scalar_get(shell.env, "PATH");
			char		*standard = NULL;
			int			found = 0;

			if (flags & DESCRIBE_STDPATH) {
				standard = command_standard_path();
				path_value = standard;
			}

			if (!(flags & DESCRIBE_ALL)) {
				char *path = command_path(name, path_value);
				if (path && (!strcmp(path, name) || shell.options.posix) && !is_executable(path)) {
					free(path);
					path = NULL;
				}
				if (path) {
					char *shown = absolute_path(path, flags);
					describe_file(name, shown, flags);
					free(shown);
					found = 1;
				}
				free(path);
				free(standard);
				return (found);
			}

			char **paths = command_path_all(name, path_value);
			for (int i = 0; paths && paths[i]; ++i) {
				char *shown = absolute_path(paths[i], flags);
				describe_file(name, shown, flags);
				free(shown);
				found = 1;
			}
			array_free(paths);
			free(standard);
			return (found);
		}

	#pragma endregion

	#pragma region "Describe"

		// describe_command de bash: alias, palabra reservada, función, builtin y fichero, en ese
		// orden. Sin -a, solo el primero. Devuelve 1 si hay alguna coincidencia
		int describe_command(const char *name, int flags) {
			const int	all = (flags & DESCRIBE_ALL);
			int			found = 0;

			if (describe_alias(name, flags)) {
				if (!all) return (1);
				found = 1;
			}
			if (describe_keyword(name, flags)) {
				if (!all) return (1);
				found = 1;
			}
			if (describe_function(name, flags)) {
				if (!all) return (1);
				found = 1;
			}
			if (describe_builtin(name, flags)) {
				if (!all) return (1);
				found = 1;
			}

			// Una ruta no se busca: vale si se puede ejecutar
			if (strchr(name, '/') && is_executable(name)) {
				describe_file(name, name, flags);
				return (1);
			}

			if (!all || (flags & DESCRIBE_FORCE_PATH)) {
				t_hash *hash = (strchr(name, '/')) ? NULL : hash_find(name, 1);
				if (hash) {
					char *description = ft_strjoin_sep(name, " is hashed (", hash->path, J_FREE_NONE);
					description = ft_strjoin(description, ")", J_FREE_VAL_1);
					if (flags & DESCRIBE_PATH_ONLY)	printf("%s\n", hash->path);
					else							describe_print(flags, "file", description, hash->path);
					free(description);
					return (1);
				}
			}

			if (strchr(name, '/')) return (found);
			return (describe_path(name, flags) || found);
		}

	#pragma endregion

#pragma endregion

#pragma region "Type"

	int bt_type(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "afptP", NULL, long_opts, "type [-afptP] name [name ...]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_type_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		// Como en bash, la última de -p, -t y -P manda sobre las otras
		int flags = DESCRIBE_SHORT;
		for (t_opt_value *option = result->options; option; option = option->next) {
			if (option->opt == 'a') flags |= DESCRIBE_ALL;
			if (option->opt == 'f') flags |= DESCRIBE_NO_FUNCS;
			if (option->opt == 'p') flags = (flags | DESCRIBE_PATH_ONLY) & ~(DESCRIBE_TYPE | DESCRIBE_SHORT);
			if (option->opt == 't') flags = (flags | DESCRIBE_TYPE) & ~(DESCRIBE_PATH_ONLY | DESCRIBE_SHORT);
			if (option->opt == 'P') flags = (flags | DESCRIBE_PATH_ONLY | DESCRIBE_FORCE_PATH) & ~(DESCRIBE_TYPE | DESCRIBE_SHORT);
		}

		int failed = 0;
		for (int i = 0; i < result->argc; ++i) {
			int found = describe_command(result->argv[i], flags);
			fflush(stdout);
			if (!found && !(flags & (DESCRIBE_PATH_ONLY | DESCRIBE_TYPE))) error_print("type: %s: not found", result->argv[i]);
			if (!found) failed = 1;
		}

		return (free_options(result), builtin_write_check("type", failed));
	}

#pragma endregion
