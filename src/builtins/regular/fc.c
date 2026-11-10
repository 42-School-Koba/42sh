#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "terminal/input.h"
	#include "terminal/readinput/history.h"
	#include "executor/executor.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	
	#include <sys/wait.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_fc_help(int format, int no_print) {
			char *name = "fc";
			char *syntax = "fc [-e ename] [-lnr] [first] [last] or fc -s [pat=rep] [command]";
			char *description = "Display or execute commands from the history list.";
			char *msg =
			"    fc is used to list or edit and re-execute commands from the history list.\n"
			"    FIRST and LAST can be numbers specifying the range, or FIRST can be a\n"
			"    string, which means the most recent command beginning with that\n"
			"    string.\n\n"

			"    Options:\n"
			"      -e ENAME  select which editor to use.  Default is FCEDIT, then EDITOR,\n"
			"                then vi\n"
			"      -l        list lines instead of editing\n"
			"      -n        omit line numbers when listing\n"
			"      -r        reverse the order of the lines (newest listed first)\n\n"

			"    With the `fc -s [pat=rep ...] [command]' format, COMMAND is\n"
			"    re-executed after the substitution OLD=NEW is performed.\n\n"

			"    A useful alias to use with this is r='fc -s', so that typing `r cc'\n"
			"    runs the last command beginning with `cc' and typing `r' re-executes\n"
			"    the last command.\n\n"

			"    Exit Status:\n"
			"      Returns success or status of executed command; non-zero if an error occurs.\n";

			if (!no_print) print(STDOUT_FILENO, NULL, P_RESET);

			if (format == HELP_SYNTAX) {
				print(STDOUT_FILENO, ft_strjoin(name, ": ", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, ft_strjoin(syntax, "\n", 0), P_FREE_JOIN);
			}

			if (format == HELP_DESCRIPTION) {
				print(STDOUT_FILENO, ft_strjoin(name, " - ", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, ft_strjoin(description, "\n", 0), P_FREE_JOIN);
			}

			if (format == HELP_NORMAL) {
				print(STDOUT_FILENO, ft_strjoin(name, ": ", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, ft_strjoin(syntax, "\n", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, ft_strjoin(msg, "\n", 0), P_FREE_JOIN);
			}

			if (format == HELP_MANPAGE) {
				print(STDOUT_FILENO, "NAME\n", P_JOIN);
				print(STDOUT_FILENO, ft_strjoin_sep("    ", name, " - ", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, ft_strjoin(description, "\n\n", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, "SYNOPSYS\n", P_JOIN);
				print(STDOUT_FILENO, ft_strjoin_sep("    ", syntax, "\n\n", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, "DESCRIPTION\n", P_JOIN);
				print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, ft_strjoin(msg, "\n\n", 0), P_FREE_JOIN);
				print(STDOUT_FILENO, "SEE ALSO\n    42sh(1)\n\n", P_JOIN);
			}

			if (!no_print) print(STDOUT_FILENO, NULL, P_PRINT);

			return (0);
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"fc 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Get Position"

	static int fc_get_position(int offset, char *query, size_t *out) {
		if (!ft_isdigit_s(query)) {
			if (history_position_query(offset , query, out)) {
				exit_error(E_FC_NO_COMMAND, 1, "fc", NULL, EE_FREE_NONE, EE_RETURN);
				return (1);
			}
		} else {
			int number = atoi(query);
			if (!strcmp(query, "-0")) {
				exit_error(E_FC_RANGE, 1, "fc", NULL, EE_FREE_NONE, EE_RETURN);
				return (1);
			}
			if (!strcmp(query, "0")) number = -1;
			if (history_position_offset(number, out)) history_position_offset(-1, out);
		}

		return (0);
	}

#pragma endregion

#pragma region "Execute"

	#pragma region "Read File"

		static char *read_whole_file(const char *path) {
			t_text	text = {0};
			char	buffer[4096];
			int		fd = open(path, O_RDONLY | O_CLOEXEC);
			ssize_t	bytes;

			if (fd < 0) return (ft_strdup(""));
			while ((bytes = read(fd, buffer, sizeof(buffer))) > 0) text_append(&text, buffer, (size_t)bytes);
			close(fd);

			if (!text.len) return (text_free(&text), ft_strdup(""));
			return (text_take(&text));
		}

	#pragma endregion

	#pragma region "Execute"

		// Como bash, la orden se muestra en stderr, ocupa en el historial el lugar de fc y se ejecuta.
		// Los errores tienen el formato de la entrada actual
		static int fc_execute(char *command) {
			size_t len = strlen(command);
			while (len && command[len - 1] == '\n') command[--len] = '\0';
			if (!len) return (0);

			t_input_source source = SOURCE_EVAL;
			if (shell.mode == MD_INTERACTIVE) source = SOURCE_INTERACTIVE;

			dprintf(STDERR_FILENO, "%s\n", command);
			if (shell.options.history) history_add(command, 0);

			t_cleanup cleanup;
			cleanup_push(&cleanup, free, command);
			int exit_code = run_string(command, source);
			cleanup_pop(&cleanup);
			return (exit_code);
		}

	#pragma endregion

#pragma endregion

#pragma region "Replace (-s)"

	static int fc_replace(t_parse_result *result) {
		int no_command = 1;

		// Check if there are more than one command
		for (int i = 0; i < result->argc; ++i) {
			if (!strchr(result->argv[i], '=')) {
				if (i < result->argc - 1) {
					exit_error(E_FC_ARGS, 1, "fc", NULL, EE_FREE_NONE, EE_RETURN);
					return (1);
				}
				no_command = 0;
				break;
			}
		}

		// Remove fc command from the history
		history_remove_last_if_added(1);

		// Set start position
		size_t start = history_position();
		if (!no_command && result->argc && fc_get_position(-1, result->argv[result->argc - 1], &start)) return (1);

		HIST_ENTRY *entry = history_entry_position(start);
		if (!entry || !entry->line) {
			char prefix[4096];
			parser_runtime_prefix(prefix, sizeof(prefix));
			dprintf(STDERR_FILENO, "%s: fc: no command found\n", prefix);
			return (1);
		}
		char *command = ft_strdup(entry->line);
		if (!command) return (exit_error(E_NO_MEMORY, 1, "fc", NULL, EE_FREE_NONE, EE_RETURN));

		for (int i = 0; i < result->argc; ++i) {
			if (strchr(result->argv[i], '=')) {
				char *key = NULL, *value = NULL;
				get_key_value(result->argv[i], &key, &value, '=');

				if (key && *key) {
					char *find = command;
					while ((find = strstr(find, key))) {
						int len = (find - command) + ft_strlen(value);
						char *new_command = replace_substring(command, find - command, ft_strlen(key), value);
						if (!new_command) break;
						free(command);
						command = new_command;
						find = command + len;
					}
					free(key);
					free(value);
				} else {
					exit_error(E_FC_INVALID_FORMAT, 1, "fc", NULL, EE_FREE_NONE, EE_RETURN);
					free(command);
					free(key);
					free(value);
					return (1);
				}
			}
		}

		int ret = fc_execute(command);
		free(command);

		return (ret);
	}

#pragma endregion

#pragma region "List (-lnr)"

	static int fc_list(t_parse_result *result) {
		// Set start and end position
		history_set_pos_last();
		size_t	start = 0, end = 0;
		start = end = history_position();
		if (result->argc > 0 && fc_get_position(-1, result->argv[0], &start))	return (1);
		if (result->argc > 1 && fc_get_position(-1, result->argv[1], &end))		return (1);
		if (end < start) {
			int tmp = start;
			start = end;
			end = tmp;
		}

		history_print_range(start, end, has_option(result, 'r', 0), has_option(result, 'n', 0));

		return (0);
	}

#pragma endregion

#pragma region "Edit (-e)"

	#pragma region "Editor"

		static int default_editor(t_parse_result *result, char **editor, const char *cmd) {
			if (!result || !editor) return (1);

			char *name = NULL;

			if (cmd) {
				name	= get_fullpath_command(cmd, 0);
				*editor = get_fullpath_command(name, 1);
			}

			if (!cmd && !*editor) {
				free(name);
				name	= get_fullpath_command(variable_scalar_get(shell.env, "FCEDIT"), 0);
				*editor = get_fullpath_command(name, 1);
			}
			if (!cmd && !*editor) {
				free(name);
				name	= get_fullpath_command(variable_scalar_get(shell.env, "EDITOR"), 0);
				*editor = get_fullpath_command(name, 1);
			}
			if (!cmd && !*editor) {
				free(name);
				name	= get_fullpath_command(variable_scalar_get(shell.env, "VISUAL"), 0);
				*editor = get_fullpath_command(name, 1);
			}
			if (!cmd && !*editor) {
				*editor = get_fullpath_command(realpath("/usr/bin/editor", NULL), 1);
				if (access(*editor, X_OK) == -1) { free(*editor); *editor = NULL; }
			}
			if (!cmd && !*editor) {
				*editor = get_fullpath_command("nano", 1);
				if (access(*editor, X_OK) == -1) { free(*editor); *editor = NULL; }
			}
			if (!cmd && !*editor) {
				*editor = get_fullpath_command("vi", 1);
				if (access(*editor, X_OK) == -1) { free(*editor); *editor = NULL; }
			}
			if (!cmd && !*editor) {
				*editor = get_fullpath_command("ed", 1);
				if (access(*editor, X_OK) == -1) { free(*editor); *editor = NULL; }
			}

			if (!*editor || access(*editor, F_OK) == -1) {
				if (name)		exit_error(E_CMD_NOT_FOUND, 1, ft_strjoin("fc: ", name, J_FREE_NONE), NULL, EE_FREE_VAL1, EE_RETURN);
				else			exit_error(E_FC_NO_EDITOR,  1, "fc",                                  NULL, EE_FREE_NONE, EE_RETURN);
				free(name); free(*editor); *editor = NULL;
				return (1);
			}

			if (is_directory((char *)(*editor))) {
				exit_error(E_CMD_NOT_FOUND, 1, ft_strjoin("fc: ", name, J_FREE_NONE), NULL, EE_FREE_VAL1, EE_RETURN);
				free(name); free(*editor); *editor = NULL;
				return (1);
			}

			if (access(*editor, X_OK) == -1) {
				exit_error(E_CMD_EXEC, 1, ft_strjoin("fc: ", name, J_FREE_NONE), NULL, EE_FREE_VAL1, EE_RETURN);
				free(name); free(*editor); *editor = NULL;
				return (1);
			}

			free(name);
			return (0);
		}

	#pragma endregion

	#pragma region "Edit"

		static int fc_edit(t_parse_result *result) {
			// Find editor command
			char *editor = NULL;
			if (default_editor(result, &editor, get_option_value(result, 'e', 0)))		return (1);

			// Remove fc command from the history
			history_remove_last_if_added(1);

			// Set start and end position
			history_set_pos_last();
			size_t	start = 0, end = 0;
			start = end = history_position();
			if (result->argc > 0 && fc_get_position(-1, result->argv[0], &start))	return (free(editor), 1);
			if (result->argc > 1 && fc_get_position(-1, result->argv[1], &end))		return (free(editor), 1);
			if (result->argc == 1) end = start;
			if (end < start) {
				int tmp = start;
				start = end;
				end = tmp;
			}

			// Create temp file
			int fd = tmp_find_fd_path(ft_mkdtemp(NULL, "fc_edit"));
			if (fd == -1) {
				free(editor);
				return (exit_error(E_TMP_CREATE, 1, "fc", NULL, EE_FREE_NONE, EE_RETURN));
			}

			for (size_t i = start; i <= end; ++i) {
				HIST_ENTRY *entry = history_entry_position(i);
				if (entry && entry->line) {
					if (i != start) write(fd, "\n", 1);
					if (write(fd, entry->line, entry->length) == -1) {
						free(editor);
						tmp_delete_fd(fd);
						return (exit_error(E_TMP_WRITE, 1, "fc", NULL, EE_FREE_NONE, EE_RETURN));
					}
				}
			}
			close(fd);

			// Fork and execute the editor
			char *tmp_file = tmp_find_path_fd(fd);

			// El editor es un trabajo en primer plano: tiene el terminal y Ctrl+Z lo detiene
			t_job *job = job_start(1);
			pid_t pid = -1;
			if (job) pid = job_spawn(job);
			if (pid < 0) {
				job_abandon(job);
				free(editor);
				tmp_delete_path(tmp_file);
				return (1);
			}
			if (pid == 0) {
				// Si execve falla, el hijo sale liberando lo suyo y lo de la pila de limpieza
				char *const args[] = { editor, tmp_file, NULL};
				char **env = variable_to_array(shell.env);
				execve(editor, args, env);
				error_print("%s: %s", editor, strerror(errno));
				array_free(env);
				free(editor);
				exit_error(NOTHING, 127, NULL, NULL, EE_FREE_NONE, EE_EXIT);
			}
			job_add_process(job, pid, ft_strdup(editor));
			if (job_wait(job, NULL)) {
				free(editor);
				tmp_delete_path(tmp_file);
				return (1);
			}

			// Se ejecuta lo que haya quedado en el fichero
			free(editor);
			char *command = read_whole_file(tmp_file);
			tmp_delete_path(tmp_file);
			if (!command) return (exit_error(E_NO_MEMORY, 1, "fc", NULL, EE_FREE_NONE, EE_RETURN));

			int ret = fc_execute(command);
			free(command);

			return (ret);
		}

	#pragma endregion

#pragma endregion

#pragma region "FC (Fix Command)"

	static void release_options(void *data) {
		free_options(data);
	}

	int bt_fc(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",    NO_ARGUMENT, 0},
			{"version", NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "se:lnr", NULL, long_opts, "fc [-e ename] [-lnr] [first] [last] or fc -s [pat=rep] [command]", IGNORE_NUMBER);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_fc_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		// Las órdenes que ejecuta fc pueden no volver, como un exit: las opciones se apuntan
		int			ret = 0;
		t_cleanup	cleanup;
		cleanup_push(&cleanup, release_options, result);

		if (!result->options)				ret = fc_edit(result);
		else if (has_option(result, 's', 0))	ret = fc_replace(result);
		else if (has_option(result, 'l', 0))	ret = fc_list(result);
		else if (has_option(result, 'e', 0))	ret = fc_edit(result);

		cleanup_pop(&cleanup);
		return (free_options(result), ret);
	}

#pragma endregion

#pragma region "Info"

	// fc [-e ename] [first] [last]
	//
	// -e ENAME  select which editor to use.  Default is FCEDIT, then EDITOR, then vi
	//
	//	el comando propio (fc ...) no se añade al historial (o se elimina el comando y el evento se reduce en 1)
	//	[ENAME] tiene que ser un programa válido (absoluto o relativo) (ojo, porque parece que no muestra programas interactivos, por ejemplo fc -e ./42sh echo)
	//	si no se indica [ENAME] se usará la variable EDITOR, si no, VISUAL, si no, se buscará en "/usr/bin/editor" y por ultimo se usará "nano". Si todo eso falla, muestra un error
	//	[first] [last] son números de eventos del comando
	//	si [first] [last] no se indican, se utilizará el último comando
	//	si [-first] [-last] se aplica offset a partir del último comando
	//	si [first] solo, se aplica desde el último comando hasta [first]
	//	si [first] es un string, se muestra desde el último comando hasta la primera coincidencia (empezando por la cadena)
	//	si [first] [last] son strings, utiliza los rangos de las coincidencias. Siempre se empieza la busqueda desde el último comando independientemente de si es [first] o [last]

	//	si hay fallo de sintaxis en un comando de la lista, se muestra el error y no se siguen ejecutando comandos, pero hasta llegar ahí si se ejecutan

	// fc -s [pat=rep] [command]
	//
	//	reemplaza y ejecuta (añade el comando al historial)
	//	pueden haber varios reemplazos (fc -s a=b b=c c=d)
	//	[command] es el número de evento del comando
	//	si [command] no se indica, se utilizará el último comando
	//	si [+command] se aplica offset a partir del primer comando
	//	si [-command] se aplica offset a partir del último comando
	//	si [command] es un string, se aplica la primera coincidencia empezando desde el último comando
	//	

	// fc [-lnr] [first] [last]
	//
	// -l        list lines instead of editing
	// -n        omit line numbers when listing
	// -r        reverse the order of the lines (newest listed first)
	//
	//	[-nr] no tienen efecto (se ignoran) si [-l] no está.
	//	[first] [last] son números de eventos del comando
	//	si [first] [last] no se indican, se utilizarán los últimos 16 comandos
	//	si [-first] [-last] se aplica offset a partir del último comando
	//	si [first] solo, se aplica desde el último comando hasta [first]
	//	si [first] es un string, se muestra desde el último comando hasta la primera coincidencia (empezando por la cadena)
	//	si [first] [last] son strings, utiliza los rangos de las coincidencias. Siempre se empieza la busqueda desde el último comando independientemente de si es [first] o [last]

	// Nota:	si se juntan flags, tiene prioridad [--help], [--version], [-s], [-l], [-e]
	//			pero si está [-e], por ejemplo (fc -sle vim 500) se ignora vim si existe un argumento más, si solo está vim, se considera [command]

#pragma endregion
