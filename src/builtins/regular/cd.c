#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "expansion/expansion.h"
	#include "executor/xtrace.h"

	#include <sys/stat.h>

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

#pragma region "Paths"

	// El valor de una variable, o NULL si no existe o no tiene valor (declarada sin asignar),
	// como get_string_value de bash: HOME= es un directorio vacío, pero sin valor no hay HOME
	static const char *string_value(const char *name) {
		t_var *var = variable_get(shell.env, name, 1);
		shell.error = 0;
		if (!var || (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE))) return (variable_scalar_get(shell.env, name));
		return (var->data.scalar);
	}

	static int is_directory_path(const char *path) {
		struct stat info;

		return (!stat(path, &info) && S_ISDIR(info.st_mode));
	}

	// Como sh_canonpath de bash con PATH_CHECKDOTDOT y PATH_CHECKEXISTS: quita los «.» y los «..»
	// sin seguir los enlaces y comprueba que cada trozo recorrido es un directorio. Un «//» inicial
	// se conserva, pero no tres barras. NULL si algún trozo no existe o no es un directorio
	static char *canonical_path(const char *path) {
		char *result = ft_strdup(path);
		if (!result) return (NULL);

		int rooted = (path[0] == '/');
		int double_slash = (rooted && path[1] == '/' && path[2] != '/');
		char *base = result + rooted + double_slash;
		char *p = base, *q = base, *dotdot = base;

		while (*p) {
			if (*p == '/') p++;
			else if (p[0] == '.' && (p[1] == '/' || !p[1])) p++;
			else if (p[0] == '.' && p[1] == '.' && (p[2] == '/' || !p[2])) {
				p += 2;
				if (q > dotdot) {
					char saved = *q;
					*q = '\0';
					if (!is_directory_path(result)) return (free(result), NULL);
					*q = saved;
					while (--q > dotdot && *q != '/') ;
				} else if (!rooted) {
					if (q != base) *q++ = '/';
					*q++ = '.';
					*q++ = '.';
					dotdot = q;
				}
			} else {
				if (q != base) *q++ = '/';
				while (*p && *p != '/') *q++ = *p++;
				char saved = *q;
				*q = '\0';
				if (!is_directory_path(result)) return (free(result), NULL);
				*q = saved;
			}
		}

		if (q == result) *q++ = (rooted) ? '/' : '.';
		*q = '\0';

		return (result);
	}

	// DIR unido a BASE con una barra, como sh_makepath. Una BASE vacía es «.»
	static char *join_path(const char *base, const char *dir) {
		if (!base || !*base) base = ".";

		size_t len = ft_strlen(base);
		const char *separator = (len && base[len - 1] == '/') ? "" : "/";

		return (ft_strjoin_sep(base, separator, dir, J_FREE_NONE));
	}

	// La ruta absoluta de DIR a partir del directorio lógico, como make_absolute
	static char *absolute_path(const char *dir) {
		if (dir[0] == '/' || !shell.dirs.cwd) return (ft_strdup(dir));
		return (join_path(shell.dirs.cwd, dir));
	}

#pragma endregion

#pragma region "Change Dir"

	// Fija el directorio lógico. Si no se pudo canonizar, pregunta antes a getcwd, como resetpwd
	static void set_working_directory(char *target, int ask_getcwd) {
		if (ask_getcwd) {
			char *cwd = get_cwd("cd");
			if (cwd) {
				free(target);
				target = cwd;
			}
		}

		free(shell.dirs.cwd);
		shell.dirs.cwd = target;
	}

	// Como change_to_directory de bash: 1 si cambia de directorio, 0 con errno si no.
	// En modo lógico se entra en la ruta canonizada y, si falla, en la que escribió el usuario
	static int change_to_directory(const char *dir, int physical) {
		if (!shell.dirs.cwd) shell.dirs.cwd = get_cwd("chdir");

		char *absolute = absolute_path(dir);
		if (!absolute) return (errno = ENOMEM, 0);

		char *target = (physical) ? physical_path(absolute) : canonical_path(absolute);
		int canon_failed = 0;

		if (target && *target) free(absolute);
		else {
			free(target);
			target = absolute;
			canon_failed = 1;
		}

		if (!chdir((physical) ? dir : target)) {
			set_working_directory(target, canon_failed);
			return (1);
		}

		if (physical) return (free(target), 0);

		int error = errno;
		if (!chdir(dir)) {
			set_working_directory(target, 1);
			return (1);
		}

		free(target);
		errno = error;
		return (0);
	}

	// Un fallo al asignar PWD u OLDPWD se avisa como en cualquier asignación, sin el nombre del builtin
	static int bind_variable(const char *name, const char *value) {
		// Sin valor (PWD sin definir), la variable queda declarada y vacía, como en bash
		t_var *var = (value) ? NULL : variable_get(shell.env, name, 1);
		shell.error = 0;
		if (var && !(var->flags & (VAR_READONLY | VAR_ARRAY | VAR_ASSOCIATIVE))) {
			free(var->data.scalar);
			var->data.scalar = NULL;
			return (0);
		}

		if (!variable_scalar_set(shell.env, name, value, 0, VAR_NONE, 0)) return (0);

		if (shell.error == E_VAR_READONLY) error_print("%s: readonly variable", name);
		return (1);
	}

	// Como bindpwd de bash: OLDPWD toma el valor de $PWD y PWD el del directorio nuevo. Con -P,
	// PWD es la ruta física; con -e, no poder averiguarla es un error
	static int bind_pwd(int physical, int eflag, int write_failed) {
		int ret = (write_failed) ? 1 : 0;
		int canon_failed = 0;
		char *resolved = NULL;

		if (shell.dirs.cwd && physical) {
			resolved = physical_path(shell.dirs.cwd);
			if (!resolved) canon_failed = 1;
		} else if (!shell.dirs.cwd) {
			shell.dirs.cwd = get_cwd("cd");
			if (!shell.dirs.cwd) canon_failed = 1;
		}

		char *old_pwd = (char *)string_value("PWD");
		if (old_pwd) old_pwd = ft_strdup(old_pwd);
		if (bind_variable("OLDPWD", old_pwd)) ret = 1;
		free(old_pwd);

		const char *dirname = (resolved) ? resolved : shell.dirs.cwd;
		if (bind_variable("PWD", (dirname) ? dirname : "")) ret = 1;
		free(resolved);

		if (canon_failed && eflag) ret = 1;

		return (ret);
	}

	// Escribe el directorio, como el printf de cd. 1 si falla la escritura
	static int print_directory(const char *dir) {
		if (!print(STDOUT_FILENO, ft_strjoin(dir, "\n", J_FREE_NONE), P_FREE_RESET_PRINT)) return (0);

		error_print("cd: write error: %s", strerror(errno));
		return (1);
	}

#pragma endregion

#pragma region "Cd"

	// Como absolute_pathname de bash: empieza por «/», o es «.», «..», «./...» o «../...»
	static int absolute_pathname(const char *path) {
		if (path[0] == '/') return (1);
		if (path[0] == '.' && (!path[1] || path[1] == '/')) return (1);
		if (path[0] == '.' && path[1] == '.' && (!path[2] || path[2] == '/')) return (1);
		return (0);
	}

	// Busca DIR en CDPATH. Un elemento vacío es el directorio actual y entonces no se escribe nada.
	// Devuelve 1 si ha cambiado de directorio
	static int try_cdpath(const char *cdpath, const char *dir, int physical, int *write_failed) {
		const char *start = cdpath;

		while (1) {
			const char *end = strchr(start, ':');
			size_t len = (end) ? (size_t)(end - start) : ft_strlen(start);

			char *element = ft_strndup(start, len);
			if (!element) return (0);

			if (element[0] == '~') {
				size_t prefix = strcspn(element + 1, "/");
				char *home = tilde_value(element + 1, prefix);
				if (home) {
					char *expanded = ft_strjoin(home, element + 1 + prefix, J_FREE_NONE);
					free(home);
					if (expanded) {
						free(element);
						element = expanded;
					}
				}
			}

			int printable = (element[0] != '\0');
			char *candidate = join_path(element, dir);
			free(element);
			if (!candidate) return (0);

			if (change_to_directory(candidate, physical)) {
				if (printable) *write_failed = print_directory((physical) ? candidate : shell.dirs.cwd);
				free(candidate);
				return (1);
			}
			free(candidate);

			if (!end) break;
			start = end + 1;
		}

		return (0);
	}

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

		// Manda la última de -L y -P
		int physical = shell.options.physical;
		int eflag = 0;
		for (t_opt_value *option = result->options; option; option = option->next) {
			if (option->opt == 'P') physical = 1;
			if (option->opt == 'L') physical = 0;
			if (option->opt == 'e') eflag = 1;
		}
		if (!physical) eflag = 0;

		const char *name = result->name;
		const char *dir = NULL;
		int print_path = 0;
		int write_failed = 0;

		if (!result->argc) {
			dir = string_value("HOME");
			if (!dir) {
				error_print("%s: HOME not set", name);
				return (free_options(result), 1);
			}
		} else if (result->argc > 1) {
			error_print("%s: too many arguments", name);
			return (free_options(result), 1);
		} else if (!strcmp(result->argv[0], "-")) {
			dir = string_value("OLDPWD");
			if (!dir) {
				error_print("%s: OLDPWD not set", name);
				return (free_options(result), 1);
			}
			print_path = 1;
		} else {
			dir = result->argv[0];
			const char *cdpath = variable_scalar_get(shell.env, "CDPATH");
			if (!absolute_pathname(dir) && cdpath && try_cdpath(cdpath, dir, physical, &write_failed)) {
				int ret = bind_pwd(physical, eflag, write_failed);
				return (free_options(result), ret);
			}
		}

		// El valor de HOME u OLDPWD puede cambiar al asignar las variables
		char *target = ft_strdup(dir);
		if (!target) return (free_options(result), exit_error(E_NO_MEMORY, 1, (char *)name, NULL, EE_FREE_NONE, EE_RETURN), 1);

		int changed = change_to_directory(target, physical);
		int error = errno;
		if (changed && print_path) write_failed = print_directory(target);

		// Ni con HOME ni con «cd -»: cdable_vars toma el argumento como el nombre de una variable
		// con el directorio, y cdspell (solo en modo interactivo) busca un nombre parecido
		int alternatives = (result->argc && !print_path);

		if (!changed && alternatives && shell.options.cdable_vars) {
			const char *value = variable_scalar_get(shell.env, target);
			if (value && change_to_directory(value, physical)) {
				changed = 1;
				write_failed = print_directory(value);
			} else if (value) error = errno;
		}

		if (!changed && alternatives && shell.options.cdspell && shell.mode == MD_INTERACTIVE) {
			char *corrected = correct_path(target);
			if (corrected && change_to_directory(corrected, physical)) {
				changed = 1;
				write_failed = print_directory(corrected);
			} else if (corrected) error = errno;
			free(corrected);
		}

		if (!changed) {
			char *printable = printable_name(target);
			error_print("%s: %s: %s", name, printable, strerror(error));
			free(printable);
			free(target);
			return (free_options(result), 1);
		}

		free(target);
		int ret = bind_pwd(physical, eflag, write_failed);
		return (free_options(result), ret);
	}

#pragma endregion
