#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "terminal/input.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "executor/function.h"
	#include "internal/trap.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

	#include <sys/stat.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Source"

		#pragma region "Help"

			int bt_source_help(int format, int no_print) {
				char *name = "source";
				char *syntax = "source filename [arguments]";
				char *description = "Execute commands from a file in the current shell.";
				char *msg =
					"\n"
					"Read and execute commands from FILENAME in the current shell.  The\n"
					"entries in $PATH are used to find the directory containing FILENAME.\n"
					"If any ARGUMENTS are supplied, they become the positional parameters\n"
					"when FILENAME is executed.\n"
					"\n"
					"Exit Status:\n"
					"Returns the status of the last command executed in FILENAME; fails if\n"
					"FILENAME cannot be read.\n";

				return (builtin_help(format, no_print, name, syntax, description, msg));
			}

		#pragma endregion

		#pragma region "Version"

			static int version_source() {
				char *msg =
					"source 1.0.\n"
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

		int bt_dot_help(int format, int no_print) {
			char *name = ".";
			char *syntax = ". filename [arguments]";
			char *description = "Execute commands from a file in the current shell.";
			char *msg =
				"\n"
				"Read and execute commands from FILENAME in the current shell.  The\n"
				"entries in $PATH are used to find the directory containing FILENAME.\n"
				"If any ARGUMENTS are supplied, they become the positional parameters\n"
				"when FILENAME is executed.\n"
				"\n"
				"Exit Status:\n"
				"Returns the status of the last command executed in FILENAME; fails if\n"
				"FILENAME cannot be read.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				". 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Find File"

	// Como bash: con una barra, sin sourcepath o sin PATH, el nombre tal cual; si no, el primer
	// fichero legible del PATH y, si no hay ninguno, el del directorio actual, salvo en modo
	// POSIX, donde no se busca ahí: devuelve NULL
	static char *find_source_file(const char *name) {
		const char *path = variable_scalar_get(shell.env, "PATH");
		if (strchr(name, '/') || !path || !shell.options.sourcepath) return (ft_strdup(name));

		while (1) {
			const char	*end = strchr(path, ':');
			size_t		len = strlen(path);
			if (end) len = (size_t)(end - path);

			char		*candidate = malloc(len + strlen(name) + 3);
			struct stat	info;
			if (!candidate) return (NULL);

			if (len)	sprintf(candidate, "%.*s/%s", (int)len, path, name);
			else		sprintf(candidate, "./%s", name);
			if (!stat(candidate, &info) && S_ISREG(info.st_mode) && !access(candidate, R_OK)) return (candidate);
			free(candidate);

			if (!end) break;
			path = end + 1;
		}

		if (shell.options.posix) return (NULL);
		return (ft_strdup(name));
	}

#pragma endregion

#pragma region "Dot"

	static void release_options(void *data) {
		free_options(data);
	}

	// Los posicionales de quien llama mientras el fichero usa los argumentos del .
	typedef struct s_saved_params {
		t_env		*env;
		int			argc;
		char		**argv;
		int			changes;
		t_cleanup	cleanup;
	} t_saved_params;

	static void saved_params_release(void *data) {
		t_saved_params *saved = data;

		for (int i = 0; i < saved->argc; ++i) free(saved->argv[i]);
		free(saved->argv);
		saved->argv = NULL;
		saved->argc = 0;
	}

	// Como push_dollar_vars de bash: los argumentos pasan a ser los posicionales
	static int params_push(t_saved_params *saved, int argc, char **argv) {
		saved->env = shell.env;
		saved->argc = shell.env->argc;
		saved->argv = shell.env->argv;
		saved->changes = shell.env->positional_changes;
		shell.env->argc = 0;
		shell.env->argv = NULL;
		cleanup_push(&saved->cleanup, saved_params_release, saved);

		return (positional_params_set(shell.env, argc, argv));
	}

	// Como maybe_pop_dollar_vars: vuelven los de antes, salvo que fuera de una función el
	// fichero los haya cambiado con set
	static void params_pop(t_saved_params *saved) {
		cleanup_pop(&saved->cleanup);

		t_env *env = saved->env;
		if (!shell.call_depth && env->positional_changes != saved->changes) {
			saved_params_release(saved);
			return;
		}

		positional_params_clear(env);
		env->argc = saved->argc;
		env->argv = saved->argv;
	}

	int bt_dot(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		char *syntax = ". filename [arguments]";
		if (argc && !strcmp(argv[0], "source")) syntax = "source filename [arguments]";

		t_parse_result *result = parse_options(argc, argv, "", NULL, long_opts, syntax, IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help") && !strcmp(argv[0], "source"))			return (free_options(result), bt_source_help(HELP_NORMAL, 0));
		if (find_long_option(result, "help"))										return (free_options(result), bt_dot_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version") && !strcmp(argv[0], "source"))		return (free_options(result), version_source());
		if (find_long_option(result, "version"))									return (free_options(result), version());


		char prefix[4096];
		parser_runtime_prefix(prefix, sizeof(prefix));

		if (!result->argc) {
			dprintf(STDERR_FILENO, "%s: %s: filename argument required\n%s: usage: %s\n", prefix, argv[0], argv[0], syntax);
			shell.builtin_failed = 1;
			return (free_options(result), 2);
		}

		// En modo restringido, un nombre con barra no vale, como en bash
		if (shell.restricted && strchr(result->argv[0], '/')) {
			error_print("%s: %s: restricted", argv[0], result->argv[0]);
			return (free_options(result), 1);
		}

		// Sin pila para anidar más, descarta la orden, como el SOURCENEST_MAX de bash
		if (executor_stack_exhausted()) {
			error_print("%s: maximum source nesting level exceeded (%d)", result->argv[0], shell.source_level);
			shell.discard = DISCARD_COMMAND;
			return (free_options(result), 1);
		}

		char			*path = find_source_file(result->argv[0]);
		int				ret = 1;

		// En modo POSIX, uno que no está en el PATH no se busca en el directorio actual, y un
		// shell no interactivo termina, como con un fichero que no existe
		if (!path) {
			error_print("%s: %s: file not found", argv[0], result->argv[0]);
			shell.builtin_failed = 1;
			return (free_options(result), 1);
		}
		t_cleanup		cleanup_path;
		t_cleanup		cleanup_options;
		t_call			frame;
		t_saved_params	saved;
		int				with_args = (result->argc > 1);

		// Las órdenes del fichero pueden no volver, como un exit: la ruta y las opciones se apuntan
		cleanup_push(&cleanup_options, release_options, result);
		cleanup_push(&cleanup_path, free, path);
		int ready = (path != NULL);
		// Con extdebug, BASH_ARGV y BASH_ARGC se llenan antes con los parámetros de quien llama
		if (ready && with_args && shell.options.extdebug) function_args_init();
		if (ready && with_args && params_push(&saved, result->argc - 1, result->argv + 1)) {
			params_pop(&saved);
			error_print("%s: cannot allocate memory", argv[0]);
			ready = 0;
		}

		// return termina el fichero y vuelve aquí
		if (ready) {
			shell.source_level++;
			function_source_push(&frame, path);
			frame.command = argv[0];
			// Los argumentos van a BASH_ARGV con extdebug; sin argumentos va el fichero, siempre,
			// como en bash
			if (!with_args) {
				frame.args = &path;
				frame.args_count = 1;
			} else if (shell.options.extdebug) {
				frame.args = result->argv + 1;
				frame.args_count = result->argc - 1;
			}
			ret = run_sourced(path);
			function_source_pop(&frame);
			shell.source_level--;
			shell.returning = 0;
			// La trampa RETURN, al terminar el fichero, con $? el de su última orden
			if (ret != -1 && !shell.exit) trap_run_return();
			if (with_args) params_pop(&saved);
		}
		cleanup_pop(&cleanup_path);
		cleanup_pop(&cleanup_options);
		if (ret == -1) {
			int error = errno;
			ret = 1;
			// El error del sistema no es del builtin, como file_error de bash: sigue gnu_errfmt
			char	file_prefix[4096];
			int		outer_running = shell.builtin_running;
			shell.builtin_running = 0;
			parser_runtime_prefix(file_prefix, sizeof(file_prefix));
			shell.builtin_running = outer_running;
			// En modo POSIX, un fichero que no existe termina un shell no interactivo
			if (error == EISDIR)							dprintf(STDERR_FILENO, "%s: %s: %s: is a directory\n", prefix, argv[0], path);
			else if (error == ENOENT && shell.options.posix)	dprintf(STDERR_FILENO, "%s: %s: %s: file not found\n", prefix, argv[0], result->argv[0]);
			else											dprintf(STDERR_FILENO, "%s: %s: %s\n", file_prefix, path, strerror(error));
			if (error == ENOENT && shell.options.posix) shell.builtin_failed = 1;
		}

		free(path);
		return (free_options(result), ret);
	}

#pragma endregion
