#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_cd_help(int format, int no_print) {
			char *name = "cd";
			char *syntax = "cd [-L|[-P [-e]] [-@]] [dir]";
			char *description = "Change the shell working directory.";
			char *msg =
				"    Change the current directory to DIR.  The default DIR is the value of the\n"
				"    HOME shell variable. If DIR is \"-\", it is converted to $OLDPWD.\n\n"

				"    The variable CDPATH defines the search path for the directory containing\n"
				"    DIR.  Alternative directory names in CDPATH are separated by a colon (:).\n"
				"    A null directory name is the same as the current directory.  If DIR begins\n"
				"    with a slash (/), then CDPATH is not used.\n\n"

				"    If the directory is not found, and the shell option `cdable_vars' is set,\n"
				"    the word is assumed to be  a variable name.  If that variable has a value,\n"
				"    its value is used for DIR.\n\n"

				"    Options:\n"
				"      -L        force symbolic links to be followed: resolve symbolic\n"
				"                links in DIR after processing instances of `..'\n"
				"      -P        use the physical directory structure without following\n"
				"                symbolic links: resolve symbolic links in DIR before\n"
				"                processing instances of `..'\n"
				"      -e        if the -P option is supplied, and the current working\n"
				"                directory cannot be determined successfully, exit with\n"
				"                a non-zero status\n\n"

				"    The default is to follow symbolic links, as if `-L' were specified.\n"
				"    `..' is processed by removing the immediately previous pathname component\n"
				"    back to a slash or the beginning of DIR.\n\n"

				"    Exit Status:\n"
				"      Returns 0 if the directory is changed, and if $PWD is set successfully when\n"
				"      -P is used; non-zero otherwise.\n";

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
				"cd 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Change Dir"

	static int change_dir(t_parse_result *result, char *final_path, int show_path) {
		if (!final_path) return (1);

		char *path = ft_strdup(final_path);
		if (!path) return (shell.error = E_NO_MEMORY, 1);

		int physical = 0;

		if (shell.options.cdspell && shell.mode == MD_INTERACTIVE) {
			char *corrected = correct_path(final_path);
			if (!corrected) {
				if (shell.error == E_NO_MEMORY) {
					free(path);
					return (shell.error = E_NO_MEMORY, 1);
				}
			} else {
				free(path);
				path = corrected;
				show_path = 1;
			}
		}

		if ((shell.options.physical && !result->options)  || has_option(result, 'P', 0)) {
			char *tmp = realpath(path, NULL);
			free(path);
			path = tmp;
			physical = 1;
		} else {
			char *tmp = resolve_path(path);
			free(path);
			path = tmp;
		}

		if (!path) return (shell.error = E_NO_MEMORY, 1);

		if (access(path, X_OK) == -1 || !is_directory(path) || chdir(path)) {
			free(path);
			return (shell.error = E_DIRS_NOT_FOUND, 1);
		}

		char *new_cwd = NULL;
		if (physical) {
			new_cwd = getcwd(NULL, 0);
			if (!new_cwd) {
				if (((shell.options.physical && !result->options) || has_option(result, 'P', 0)) && has_option(result, 'e', 0)) {
					free(path);
					return (1);
				}
				new_cwd = path;
				path = NULL;
			} else {
				free(path);
				path = NULL;
			}
		} else {
			new_cwd = path;
			path = NULL;
		}

		int ret = 0;

		// Update OLDPWD
		char ret_var = variable_scalar_set(shell.env, "OLDPWD", shell.dirs.cwd, 0, VAR_NONE, 0);
		if (ret_var) {
			if (shell.error == E_VAR_IDENTIFIER)	exit_error(E_VAR_IDENTIFIER, 1, (char *)result->name, ": OLDPWD",  EE_FREE_NONE, EE_RETURN);
			if (shell.error == E_VAR_READONLY)		exit_error(E_VAR_READONLY,   1, (char *)result->name, ": OLDPWD",  EE_FREE_NONE, EE_RETURN);
			ret = 1;
		}

		// Update shell state
		free(shell.dirs.cwd);
		shell.dirs.cwd = new_cwd;

		// Update PWD
		ret_var = variable_scalar_set(shell.env, "PWD", shell.dirs.cwd, 0, VAR_NONE, 0);
		if (ret_var) {
			if (shell.error == E_VAR_IDENTIFIER)	exit_error(E_VAR_IDENTIFIER, 1, (char *)result->name, ": PWD",  EE_FREE_NONE, EE_RETURN);
			if (shell.error == E_VAR_READONLY)		exit_error(E_VAR_READONLY,   1, (char *)result->name, ": PWD",  EE_FREE_NONE, EE_RETURN);
			ret = 1;
		}

		// Print path (only if OLDPWD or CDPATH or )
		if (show_path) print(STDOUT_FILENO, ft_strjoin(shell.dirs.cwd, "\n", J_FREE_NONE), P_FREE_RESET_PRINT);

		return (ret);
	}

#pragma endregion

#pragma region "CDPATH"

	char *cdpath(char *path) {
		char *cdpath = variable_scalar_get(shell.env, "CDPATH");
		if (!cdpath) return (NULL);

		char *start = cdpath;
		char *end;

		while (1) {
			end = strchr(start, ':');
			size_t len = (end) ? (size_t)(end - start) : ft_strlen(start);

			char *token;
			if (!len)	token = ft_strdup(".");
			else		token = ft_strndup(start, len);
			if (!token) return (shell.error = E_NO_MEMORY, NULL);

			char *check_path = ft_strjoin_sep(token, "/", path, J_FREE_NONE);
			free(token);
			if (!check_path) return (shell.error = E_NO_MEMORY, NULL);

			char *absolute_path = resolve_path(check_path);
			free(check_path);
			if (!absolute_path) {
				if (shell.error == E_NO_MEMORY) return (NULL);
				if (!end) break;
				start = end + 1;
				continue;
			}

			if (access(absolute_path, X_OK) == -1 || !is_directory(absolute_path)) {
				free(absolute_path);
				if (!end) break;
				start = end + 1;
				continue;
			}

			return (absolute_path);
		}

		return (NULL);
	}

#pragma endregion

#pragma region "Cd"

	int bt_cd(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "LPe", NULL, long_opts, "cd [-L|[-P [-e]] [-@]] [dir]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_cd_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());


		int ret = 0;
		int no_cdpath = 0;
		int show_path = 0;
		char *path = NULL;

		// Get initial path
		if (result->argc > 1) {
			exit_error(E_DIRS_ARGS, 1, (char *)result->name, NULL, EE_FREE_NONE, EE_RETURN);
			return (free_options(result), 1);
		} else if (!result->argc) {
			path = variable_scalar_get(shell.env, "HOME");
			no_cdpath = 1;
			if (!path) {
				exit_error(E_DIRS_HOME, 1, (char *)result->name, NULL, EE_FREE_NONE, EE_RETURN);
				return (free_options(result), 1);
			}
		} else if (!strcmp(result->argv[0], "-")) {
			path = variable_scalar_get(shell.env, "OLDPWD");
			no_cdpath = show_path = 1;
			if (!path) {
				exit_error(E_DIRS_OLDPWD, 1, (char *)result->name, NULL, EE_FREE_NONE, EE_RETURN);
				return (free_options(result), 1);
			}
		} else path = result->argv[0];

		if (path[0] == '/' || !strcmp(path, ".") || !strcmp(path, "..") || !strncmp(path, "./", 2) || !strncmp(path, "../", 3)) no_cdpath = 1;

		// Set final path
		char *final_path = NULL;
		if (no_cdpath) {
			final_path = ft_strdup(path);
			if (!final_path) {
				shell.error = E_NO_MEMORY;
				exit_error(E_NO_MEMORY, 1, (char *)result->name, NULL, EE_FREE_NONE, EE_RETURN);
				return (free_options(result), 1);
			}
		} else {
			final_path = cdpath(path);
			if (!final_path) {
				if (shell.error == E_NO_MEMORY) {
					exit_error(E_NO_MEMORY, 1, (char *)result->name, NULL, EE_FREE_NONE, EE_RETURN);
					return (free_options(result), 1);
				}
				final_path = ft_strdup(path);
				if (!final_path) {
					shell.error = E_NO_MEMORY;
					exit_error(E_NO_MEMORY, 1, (char *)result->name, NULL, EE_FREE_NONE, EE_RETURN);
					return (free_options(result), 1);
				}

			} else show_path = 1;
		}

		// Check vars
		if (!no_cdpath && shell.options.cdable_vars) {
			char *absolute_path = resolve_path(final_path);
			if (!absolute_path) {
				if (shell.error == E_NO_MEMORY) {
					free(final_path);
					exit_error(E_NO_MEMORY, 1, (char *)result->name, NULL, EE_FREE_NONE, EE_RETURN);
					return (free_options(result), 1);
				}
			} else {
				if (access(absolute_path, F_OK) == -1 || access(absolute_path, X_OK) == -1 || !is_directory(absolute_path)) {
					char *var = variable_scalar_get(shell.env, final_path);
					if (var) {
						free(absolute_path);
						absolute_path = resolve_path(var);
						if (!absolute_path) {
							if (shell.error == E_NO_MEMORY) {
								free(final_path);
								exit_error(E_NO_MEMORY, 1, (char *)result->name, NULL, EE_FREE_NONE, EE_RETURN);
								return (free_options(result), 1);
							}
						} else {
							if (access(absolute_path, X_OK) != -1 && is_directory(absolute_path)) {
								free(final_path);
								final_path = ft_strdup(var);
								if (!final_path) {
									shell.error = E_NO_MEMORY;
									free(absolute_path);
									exit_error(E_NO_MEMORY, 1, (char *)result->name, NULL, EE_FREE_NONE, EE_RETURN);
									return (free_options(result), 1);
								}
								show_path = 1;
							}
						}
					}
				}
				free(absolute_path);
			}
		}

		// Change path
		if (change_dir(result, final_path, show_path)) {
			if (shell.error == E_NO_MEMORY)											exit_error(E_NO_MEMORY,       1, (char *)result->name, NULL,       EE_FREE_NONE, EE_RETURN);
			if (shell.error == E_DIRS_NOT_FOUND) {
				if		(access(path, F_OK) != -1 && !is_directory(path))		exit_error(E_DIRS_NOT_DIR,    1, (char *)result->name, final_path, EE_FREE_NONE, EE_RETURN);
				else if (access(path, F_OK) != -1 && access(path, X_OK) == -1)	exit_error(E_DIRS_PERMISSION, 1, (char *)result->name, final_path, EE_FREE_NONE, EE_RETURN);
				else if (access(path, F_OK) == -1)								exit_error(E_DIRS_NOT_FOUND,  1, (char *)result->name, final_path, EE_FREE_NONE, EE_RETURN);
			}
			ret = 1;
		}

		free(final_path);
		return (free_options(result), ret);
	}

#pragma endregion

#pragma region "Info"

	// /home/dir/
	// ├── real_dir/
	// │	   ├── real_subdir/
	// ├── symlink -> /home/dir/real_dir/real_subdir

	// Inicialmente:
	// - symlink apunta a /home/dir/real_dir/real_subdir.

	// Caso 1: cd symlink
	//   pwd: /home/dir/symlink

	// Caso 2: cd symlink; cd -L ..    (o cd .. sin el -L)
	//   pwd: /home/dir
	//   (Usa el directorio lógico: trata symlink como parte del árbol lógico)

	// Caso 3: cd symlink; cd -P ..
	//   pwd: /home/dir/real_dir
	//   (Usa el directorio físico real: ignora el enlace simbólico y sube desde real_subdir)
	//	Si la opción [-e] se establece y el directorio del nivel inferior no se puede obtener, sale con un codigo diferente a 0 (1 probablemente)

	// - Cambia al directorio anterior ($OLDPWD)

	//	La variable CDPATH es como PATH, pero se usa para buscar rutas relativas desde esas ubicaciones en orden.
	//	Si no se encuentra una ruta válida y la opción 'cdable_vars' está activada, se tratará el argumento como una variable
	//	y si existe, se usará como ruta a seguir (siguiendo el mismo proceso de CDPATH y tal...)

	//	En CDPATH como en PATH si se pone un ':' al principio, al final o dos seguidos entremedio se considera la ruta actual.
	//	Esto también es válido con '.' como ruta.

	//	Exit Status: returns 0 if the directory is changed, and if $PWD is set successfully when -P is used; non-zero otherwise.

#pragma endregion

// Variable dinámica.
