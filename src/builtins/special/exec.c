#pragma region "Includes"
	
	#include "executor/executor.h"
	#include "terminal/terminal.h"
	#include "terminal/readinput/history.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

	#include <errno.h>
	#include <stdio.h>
	#include <string.h>
	#include <unistd.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_exec_help(int format, int no_print) {
			char *name = "exec";
			char *syntax = "exec [-cl] [-a name] [command [argument ...]] [redirection ...]";
			char *description = "Replace the shell with the given command.";
			char *msg =
				"    Execute COMMAND, replacing this shell with the specified program.\n"
				"    ARGUMENTS become the arguments to COMMAND.  If COMMAND is not specified,\n"
				"    any redirections take effect in the current shell.\n\n"
				
				"    Options:\n"
				"      -a name	 pass NAME as the zeroth argument to COMMAND\n"
				"      -c	     execute COMMAND with an empty environment\n"
				"      -l	     place a dash in the zeroth argument to COMMAND\n\n"
				
				"    If the command cannot be executed, a non-interactive shell exits, unless\n"
				"    the shell option `execfail' is set.\n\n"
				
				"    Exit Status:\n"
				"      Returns success unless COMMAND is not found or a redirection error occurs.\n";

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
				"exec 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Exec"

	#pragma region "Command"

		// Lo que exec tiene en el heap mientras intenta sustituir el shell. Va en la pila de
		// limpieza: un script vacío o binario sale del proceso desde exec_replace
		typedef struct s_exec {
			t_parse_result	*options;
			char			*path;
			char			**argv;			// copia del argv con el nombre de -a o -l
			char			**envp;
			t_cleanup		cleanup;
		} t_exec;

		static void exec_release(void *data) {
			t_exec *exec = data;

			free_options(exec->options);
			free(exec->path);
			array_free(exec->argv);
			array_free(exec->envp);
			exec->options = NULL;
			exec->path = NULL;
			exec->argv = NULL;
			exec->envp = NULL;
		}

	#pragma endregion

	#pragma region "Full Path"

		// Una ruta con / se usa tal cual, completada con el directorio actual como hace bash:
		// ./f es /dir/actual/f
		static char *full_pathname(const char *name) {
			if (name[0] == '/' || !shell.dirs.cwd) return (ft_strdup(name));

			while (name[0] == '.' && name[1] == '/') {
				name += 2;
				while (*name == '/') name++;
			}
			return (ft_strjoin_sep(shell.dirs.cwd, "/", name, J_FREE_NONE));
		}

	#pragma endregion

	#pragma region "Arguments"

		// El argv del comando. -a cambia el nombre y -l le pone un guion delante
		static char **exec_argv(t_parse_result *options) {
			const char	*name = get_option_value(options, 'a', 0);
			char		**argv = array_clone(options->argc, (const char **)options->argv);

			if (!argv) return (NULL);
			if (!name) name = options->argv[0];

			char *zeroth = NULL;
			if (has_option(options, 'l', 0))	zeroth = ft_strjoin("-", name, J_FREE_NONE);
			else								zeroth = ft_strdup(name);
			if (!zeroth) return (array_free(argv), NULL);

			free(argv[0]);
			argv[0] = zeroth;
			return (argv);
		}

		// El entorno exportado, vacío con -c. bash baja SHLVL uno: el programa ocupa el sitio
		// del shell
		static char **exec_envp(t_parse_result *options) {
			if (has_option(options, 'c', 0)) return (calloc(1, sizeof(char *)));

			char **envp = variable_to_array(shell.env);
			if (!envp) return (NULL);

			for (int i = 0; envp[i]; ++i) {
				if (strncmp(envp[i], "SHLVL=", 6)) continue;

				char level[32];
				snprintf(level, sizeof(level), "SHLVL=%d", atoi(envp[i] + 6) - 1);
				char *entry = ft_strdup(level);
				if (entry) {
					free(envp[i]);
					envp[i] = entry;
				}
				break;
			}
			return (envp);
		}

	#pragma endregion

	#pragma region "Replace"

		// Busca el comando, sin funciones ni builtins, y sustituye el shell. Si vuelve es que ha
		// fallado: devuelve el código de bash con el error avisado
		static int exec_command(t_exec *exec) {
			const char *name = exec->options->argv[0];

			if (strchr(name, '/'))	exec->path = full_pathname(name);
			else					exec->path = command_search(name, SEARCH_DEFAULT);

			if (!exec->path) {
				if (is_directory(name)) {
					error_print("exec: %s: cannot execute: %s", name, strerror(EISDIR));
					return (126);
				}
				error_print("exec: %s: not found", name);
				return (127);
			}

			exec->argv = exec_argv(exec->options);
			exec->envp = exec_envp(exec->options);
			if (!exec->argv || !exec->envp) {
				error_print("exec: %s: %s", name, strerror(ENOMEM));
				return (1);
			}

			// Como bash, el modo interactivo guarda el historial antes de desaparecer
			if (shell.mode == MD_INTERACTIVE && shell.options.history && !shell.subshell_level) history_write(NULL, -1);

			fflush(stdout);
			fflush(stderr);
			signals_default();
			int exit_code = exec_replace(exec->path, exec->argv, exec->envp);
			int error = errno;
			signals_set();

			// El aviso de execve basta si no lo encuentra. Si el fichero no es ejecutable se
			// añade el de exec, como en bash
			if (exit_code == 127) return (exit_code);
			if (is_directory(exec->path)) error = EISDIR;
			if (is_directory(exec->path) || access(exec->path, X_OK)) {
				error_print("exec: %s: cannot execute: %s", exec->path, strerror(error));
				return (126);
			}
			return (exit_code);
		}

	#pragma endregion

	#pragma region "Exec"

		// Sin comando, las redirecciones se quedan en el shell. Con comando, si falla, un shell
		// no interactivo termina salvo con shopt -s execfail, y un subshell termina siempre
		int bt_exec(int argc, char **argv) {
			t_long_option long_opts[] = {
				{"help",	NO_ARGUMENT, 0},
				{"version",	NO_ARGUMENT, 0},
				{NULL, 0, 0}
			};

			t_parse_result *result = parse_options(argc, argv, "a:cl", NULL, long_opts, "exec [-cl] [-a name] [command [argument ...]] [redirection ...]", IGNORE_OFF);
			if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

			if (find_long_option(result, "help"))		return (free_options(result), bt_exec_help(HELP_NORMAL, 0));
			if (find_long_option(result, "version"))	return (free_options(result), version());

			if (!result->argc) {
				shell.keep_redirections = 1;
				return (free_options(result), 0);
			}

			t_exec exec;
			memset(&exec, 0, sizeof(exec));
			exec.options = result;
			cleanup_push(&exec.cleanup, exec_release, &exec);

			int exit_code = exec_command(&exec);

			cleanup_pop(&exec.cleanup);
			exec_release(&exec);

			if (shell.is_child || (shell.mode != MD_INTERACTIVE && !shell.options.execfail)) shell.exit = 1;
			return (exit_code);
		}

	#pragma endregion

#pragma endregion
