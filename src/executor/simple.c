#pragma region "Includes"

	#include "executor/xtrace.h"
	#include "executor/executor.h"
	#include "expansion/expansion.h"
	#include "executor/assign.h"
	#include "executor/function.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "internal/localization.h"
	#include "internal/trap.h"
	#include "utils/utils.h"

	#include <string.h>

#pragma endregion

#pragma region "Command"

	// Todo lo que un comando simple tiene en el heap mientras se ejecuta. Va en la pila de
	// limpieza: un hijo que sale sin execve, o un exit, lo libera
	typedef struct s_command {
		int			argc;
		char		**argv;				// NULL si el argv no es del comando, como en execute_argv
		char		**envp;
		char		*path;
		char		*text;				// la orden escrita, para los mensajes
		t_saved_var	*saved;				// variables de las asignaciones temporales
		t_temporary_frame	frame;		// saved, mientras se ejecuta en el shell
		int			in_place;			// en un hijo que termina con el comando: execve sin otro fork
		t_cleanup	cleanup;
	} t_command;

	static void command_release(void *data) {
		t_command *command = data;

		temporary_frame_pop(&command->frame);
		array_free(command->argv);
		array_free(command->envp);
		free(command->path);
		free(command->text);
		saved_free(command->saved);
		command->argv = NULL;
		command->envp = NULL;
		command->path = NULL;
		command->text = NULL;
		command->saved = NULL;
	}

	static void command_begin(t_command *command) {
		memset(command, 0, sizeof(t_command));
		cleanup_push(&command->cleanup, command_release, command);
	}

	static void command_end(t_command *command) {
		cleanup_pop(&command->cleanup);
		command_release(command);
	}

#pragma endregion

#pragma region "Builtin"

	// Un builtin activo con ese nombre, o NULL
	static t_builtin *find_builtin(const char *name) {
		t_builtin *builtin = builtin_find(name);

		if (!builtin || builtin->disabled) return (NULL);
		return (builtin);
	}

	// En modo POSIX, un shell no interactivo termina si un builtin especial falla con un error
	// de uso o de asignación (shell.builtin_failed), salvo donde los fallos no cuentan, como a
	// la izquierda de || o detrás de command. Los demás errores, como shift 5, solo avisan
	static int run_builtin(const t_builtin *builtin, int argc, char **argv, int special) {
		int outer_failed = shell.builtin_failed;

		int outer_running = shell.builtin_running;

		shell.builtin_failed = 0;
		shell.builtin_running = 1;
		builtin_write_reset();
		int exit_code = builtin->execute(argc, argv);
		shell.builtin_running = outer_running;
		if (exit_code == -1) exit_code = shell.exit_code;

		if (special && shell.builtin_failed && shell.options.posix && !shell.interactive && !executor_ignoring_errors())
			shell.exit = 1;
		shell.builtin_failed = outer_failed;

		return (exit_code);
	}

#pragma endregion

#pragma region "External"

	// En el hijo: las redirecciones van antes que el aviso de un comando que no existe, como en
	// bash, así que nope 2>/dev/null no escribe nada y nope > f crea f
	// Las redirecciones ven las variables de antes de las asignaciones temporales, como en
	// bash: el entorno del comando ya está en envp, y el hijo no vuelve a necesitarlas
	// Con $'...' si el nombre tiene algo que no se imprime, como bash
	static void command_not_found(const char *name) {
		char *printable = printable_name(name);
		error_print("%s: command not found", printable);
		free(printable);
	}

	// command_not_found_handle, como bash: si existe, un comando que no se encuentra la llama
	// en el hijo, sin control de trabajos, con el comando y sus argumentos, y su código es el
	// del comando. Dentro de ella (en sus hijos) no se vuelve a llamar: un comando que tampoco
	// existe da el aviso de siempre, en vez de crear hijos sin fin como bash
	static int g_not_found_hook;

	static t_function *not_found_hook(void) {
		if (g_not_found_hook) return (NULL);
		return (function_find("command_not_found_handle"));
	}

	static void run_not_found_hook(t_function *hook, int argc, char **argv) {
		char **hook_argv = malloc((argc + 2) * sizeof(char *));
		t_cleanup cleanup;

		cleanup_push(&cleanup, free, hook_argv);
		hook_argv[0] = "command_not_found_handle";
		for (int i = 0; i < argc; ++i) hook_argv[i + 1] = argv[i];
		hook_argv[argc + 1] = NULL;
		shell.options.monitor = 0;
		g_not_found_hook = 1;
		int exit_code = function_call(hook, argc + 1, hook_argv);
		if (shell.exit) exit_code = shell.exit_code;
		cleanup_pop(&cleanup);
		free(hook_argv);
		child_exit(exit_code);
	}

	static void run_child(t_command *command, char **argv, const t_redir *redirs) {
		restore_temporary(&command->saved);
		if (redirect_apply(redirs, NULL)) child_exit(1);
		if (!command->path) {
			t_function *hook = not_found_hook();
			if (hook) run_not_found_hook(hook, command->argc, argv);
			command_not_found(argv[0]);
			child_exit(127);
		}
		exec_file(command->path, argv, command->envp);
	}

	// Como bash, el hijo recibe en _ la ruta del comando, aunque _ no esté exportada
	static char **environment_underscore(char **envp, const char *path) {
		int count = 0;

		for (int i = 0; envp[i]; ++i) {
			if (!strncmp(envp[i], "_=", 2))	free(envp[i]);
			else							envp[count++] = envp[i];
		}
		envp[count] = NULL;

		char *entry = ft_strjoin("_=", path, J_FREE_NONE);
		char **grown = realloc(envp, (count + 2) * sizeof(char *));
		if (!entry || !grown) {
			free(entry);
			array_free((grown) ? grown : envp);
			return (NULL);
		}
		grown[count++] = entry;
		grown[count] = NULL;
		return (grown);
	}

	// Busca el fichero en el padre, para la tabla hash, crea el hijo y espera a que termine.
	// command->text tiene que estar relleno para los mensajes de una muerte por señal. Sin
	// redirecciones, un comando que no existe no necesita hijo
	static int run_external(t_command *command, char **argv, const t_redir *redirs, int flags) {
		// En modo restringido no se ejecuta nada por su ruta, como en bash
		if (shell.restricted && strchr(argv[0], '/')) {
			error_print("%s: restricted: cannot specify `/' in command names", argv[0]);
			return (1);
		}

		command->path = command_search(argv[0], flags);
		if (!command->path && !redirs && !not_found_hook()) {
			command_not_found(argv[0]);
			return (127);
		}

		command->envp = variable_to_array(shell.env);
		if (command->envp) command->envp = environment_underscore(command->envp, (command->path) ? command->path : argv[0]);
		if (!command->envp) {
			error_print("%s: cannot export the environment", argv[0]);
			return (1);
		}

		if (command->in_place) run_child(command, argv, redirs);

		t_job *job = job_start(1);
		if (!job) return (1);
		pid_t pid = job_spawn(job);
		if (pid < 0) {
			job_abandon(job);
			return (shell.exit_code);
		}
		if (pid == 0) run_child(command, argv, redirs);

		job_add_process(job, pid, ft_strdup(command->text));
		return (job_wait(job, NULL));
	}

#pragma endregion

#pragma region "Autocd"

	// shopt -s autocd: en modo interactivo, un directorio solo es cd directorio
	static int is_autocd(const char *name) {
		if (!shell.options.autocd || !shell.interactive) return (0);
		return (is_directory(name));
	}

	static int run_autocd(char *directory) {
		char *cd_argv[4] = {"cd", "--", directory, NULL};

		dprintf(STDOUT_FILENO, "cd -- %s\n", directory);
		return (run_builtin(find_builtin("cd"), 3, cd_argv, 0));
	}

#pragma endregion

#pragma region "Assignments"

	#pragma region "Fatal"

		// Un error de asignación sin comando, o delante de un builtin especial en modo POSIX,
		// descarta el resto de la orden. En modo POSIX, un shell no interactivo termina, y bash -c
		// sale entonces con 127, y no con 1 como desde un script: se copia para que coincida
		static int assignment_fatal(void) {
			if (!shell.options.posix || shell.interactive) {
				shell.discard = DISCARD_COMMAND;
				return (1);
			}

			shell.exit = 1;
			if (shell.mode == MD_ARGUMENT) return (127);
			return (1);
		}

	#pragma endregion

	// Las asignaciones de delante del comando. Con un builtin especial en modo POSIX se quedan
	// en el shell, y si no, duran lo que el comando. Un fallo solo avisa, salvo en modo POSIX:
	// con un builtin especial es como sin comando, y si no, descarta la orden. Devuelve 1 si
	// hay que parar
	static int apply_assignments(t_command *command, const t_word *assigns, int special, int *exit_code) {
		if (!assigns) return (0);

		int failed = 0;
		if (special && shell.options.posix)	failed = assign_special(assigns, &command->saved);
		else								failed = assign_temporary(assigns, &command->saved);

		// Una expansión que falla nunca ejecuta el comando
		if (failed == ASSIGN_EXPANSION) {
			*exit_code = expansion_status();
			return (1);
		}

		if (!failed || !shell.options.posix) return (0);
		if (special)	*exit_code = assignment_fatal();
		else			shell.discard = DISCARD_COMMAND;
		return (1);
	}

#pragma endregion

#pragma region "Run"

	#pragma region "Redirection Failed"

		// Una redirección que falla no ejecuta el comando y deja 1. En modo POSIX, delante de un
		// builtin especial termina un shell no interactivo, como en bash, aunque esté a la
		// izquierda de || o detrás de !
		static int redirection_failed(int special) {
			if (special && shell.options.posix && !shell.interactive) shell.exit = 1;
			return (1);
		}

	#pragma endregion

	#pragma region "In Shell"

		// Las asignaciones temporales vuelven a como estaban; las de un builtin especial en modo
		// POSIX se quedan en el shell
		static void assignments_finish(t_command *command, int special) {
			temporary_frame_pop(&command->frame);
			if (!special || !shell.options.posix) {
				restore_temporary(&command->saved);
				return;
			}
			saved_free(command->saved);
			command->saved = NULL;
		}

		// eval y ., también detrás de command, como en bash: un export de dentro no deja la
		// variable temporal en el shell (temporary_propagate)
		static int runs_source(char **argv) {
			int i = 0;
			if (!strcmp(argv[0], "command")) {
				i = 1;
				while (argv[i] && argv[i][0] == '-' && strcmp(argv[i], "--")) i++;
				if (argv[i] && !strcmp(argv[i], "--")) i++;
			}
			if (!argv[i]) return (0);
			return (!strcmp(argv[i], "eval") || !strcmp(argv[i], ".") || !strcmp(argv[i], "source"));
		}

		static t_temporary_kind temporary_kind(char **argv, const t_function *function) {
			if (function)			return (TEMPORARY_FUNCTION);
			if (runs_source(argv))	return (TEMPORARY_SOURCE);
			return (TEMPORARY_BUILTIN);
		}

		// Una función, un builtin o autocd se ejecutan en el shell: las redirecciones se deshacen
		// al terminar, salvo con exec sin comando, que las deja
		static int run_in_shell(t_command *command, const t_node *node, t_function *function, const t_builtin *builtin, int special) {
			t_redirections	undo;
			t_xtrace_hold	hold;
			int				exit_code = 1;

			// Como bash, las asignaciones se expanden antes que las redirecciones (sus
			// sustituciones corren antes), pero las redirecciones ven los valores de antes de las
			// temporales; las de un builtin especial en modo POSIX ya se quedan
			xtrace_hold(&hold);
			int failed = apply_assignments(command, node->simple.assigns, special, &exit_code);
			if (command->saved && (!special || !shell.options.posix))
				temporary_frame_push(&command->frame, &command->saved, temporary_kind(command->argv, function));
			temporary_hide(command->saved);
			redirect_begin(&undo, REDIRECT_DEFAULT);
			if (!failed && redirect_apply(node->redirs, &undo)) {
				xtrace_release(&hold);
				redirect_restore(&undo);
				temporary_show(command->saved);
				assignments_finish(command, special);
				return (redirection_failed(special));
			}
			temporary_show(command->saved);

			if (!failed && builtin && declare_is_declaration(command->argv[0]))	xtrace_declaration(command->argc, command->argv);
			else if (!failed)											xtrace_words(command->argc, command->argv);
			xtrace_release(&hold);
			if (!failed) {
				shell.keep_redirections = 0;
				if (function)		exit_code = function_call(function, command->argc, command->argv);
				else if (builtin)	exit_code = run_builtin(builtin, command->argc, command->argv, special);
				else				exit_code = run_autocd(command->argv[0]);
			}
			assignments_finish(command, special);

			if (shell.keep_redirections)	redirect_keep(&undo);
			else							redirect_restore(&undo);
			shell.keep_redirections = 0;
			return (exit_code);
		}

	#pragma endregion

	#pragma region "Job Word"

		// %trabajo & se ejecuta en el shell, sin fork, para hacer bg (execute_background)
		static int g_async_job_word;

		// Las comillas de la palabra, para auto_resume, que no mira las palabras entrecomilladas
		static int word_quoted(const t_word *word) {
			return (word && strpbrk(word->text, "'\"\\") != NULL);
		}

		// fg o bg con argv detrás, como si se hubiera escrito «fg argv...». Devuelve su código
		static int run_job_builtin(const char *name, int argc, char **argv) {
			char **arguments = calloc(argc + 2, sizeof(char *));
			arguments[0] = (char *)name;
			for (int i = 0; i < argc; ++i) arguments[i + 1] = argv[i];

			t_cleanup cleanup;
			cleanup_push(&cleanup, free, arguments);
			int exit_code = run_builtin(find_builtin(name), argc + 1, arguments, 0);
			cleanup_pop(&cleanup);
			free(arguments);
			return (exit_code);
		}

		// Como execute_simple_command de bash: una orden que empieza por % es fg con esas palabras
		// (bg si va con &), sin redirecciones ni asignaciones. Con auto_resume y control de trabajos,
		// una orden de una sola palabra sin comillas ni redirecciones que nombra un trabajo
		// detenido lo reanuda: exact, la orden entera; substring, una parte (sin distinguir
		// mayúsculas); otro valor, el principio. Devuelve 1 si la orden era eso, con el código
		static int run_job_word(t_command *command, const t_node *node, int *exit_code) {
			int async = g_async_job_word;
			g_async_job_word = 0;

			// Las asignaciones de delante se hacen y se deshacen, como en bash, y salen en la traza
			if (command->argv[0][0] == '%') {
				if (apply_assignments(command, node->simple.assigns, 0, exit_code)) {
					restore_temporary(&command->saved);
					return (1);
				}
				xtrace_words(command->argc, command->argv);
				if (async)	*exit_code = run_job_builtin("bg", command->argc, command->argv);
				else		*exit_code = run_job_builtin("fg", command->argc, command->argv);
				restore_temporary(&command->saved);
				return (1);
			}

			const char *mode = variable_scalar_get(shell.env, "auto_resume");
			shell.error = 0;
			if (!mode || async || command->argc != 1 || !command->argv[0][0] || node->redirs) return (0);
			if (!job_control_active() || word_quoted(node->simple.words)) return (0);

			int match = JOB_MATCH_PREFIX;
			if (!strcmp(mode, "exact"))				match = JOB_MATCH_EXACT;
			else if (!strcmp(mode, "substring"))	match = JOB_MATCH_SUBSTRING;
			t_job *job = job_find_stopped(command->argv[0], match);
			if (!job) return (0);

			char spec[32];
			char *argv[] = { spec, NULL };
			snprintf(spec, sizeof(spec), "%%%d", job->number);
			xtrace_words(command->argc, command->argv);
			*exit_code = run_job_builtin("fg", 1, argv);
			return (1);
		}

		// a &, con a empezando por %: se ejecuta en el shell, y el código es el de bg
		int execute_async_job_word(const t_node *node) {
			g_async_job_word = 1;
			int exit_code = execute_simple(node);
			g_async_job_word = 0;
			return (exit_code);
		}

	#pragma endregion

	// Como bash: primero las funciones y después los builtins, salvo que en modo POSIX los
	// builtins especiales van antes que las funciones
	static int run_command(t_command *command, const t_node *node) {
		int job_exit_code = 0;
		if (run_job_word(command, node, &job_exit_code)) return (job_exit_code);

		const t_builtin	*builtin = find_builtin(command->argv[0]);
		int				special = (builtin && builtin->special);
		t_function		*function = function_find(command->argv[0]);
		int				exit_code = 1;

		if (special && shell.options.posix) function = NULL;
		if (function) return (run_in_shell(command, node, function, NULL, 0));
		if (builtin || is_autocd(command->argv[0])) return (run_in_shell(command, node, NULL, builtin, special));

		// Las de un comando externo solo son para su entorno: el locale del shell no avisa
		locale_quiet(1);
		options_quiet(1);
		int failed = apply_assignments(command, node->simple.assigns, 0, &exit_code);
		if (failed) restore_temporary(&command->saved);
		options_quiet(0);
		locale_quiet(0);
		if (failed) return (exit_code);

		command->text = node_text(node);
		xtrace_words(command->argc, command->argv);
		exit_code = run_external(command, command->argv, node->redirs, SEARCH_DEFAULT);
		locale_quiet(1);
		options_quiet(1);
		restore_temporary(&command->saved);
		options_quiet(0);
		locale_quiet(0);
		return (exit_code);
	}

	#pragma region "Null Command"

		// Sin palabras: las redirecciones se aplican y se deshacen, y las asignaciones se quedan
		// en el shell. Una asignación que falla termina un shell no interactivo, como en bash
		static int run_null_command(const t_node *node) {
			t_redirections	undo;
			int				exit_code = 0;

			t_xtrace_hold hold;
			xtrace_hold(&hold);
			redirect_begin(&undo, REDIRECT_NULL_COMMAND);
			// Como bash, primero las asignaciones y después las redirecciones, que ya ven los
			// valores nuevos: una redirección que falla deja las variables asignadas
			int substitutions = command_substitutions();
			int failed = assign_permanent(node->simple.assigns);
			int redirect_failed = (!failed && redirect_apply(node->redirs, &undo));
			xtrace_release(&hold);

			// Como bash, sin comando el código es el de la última sustitución de comandos
			if (failed == ASSIGN_EXPANSION)						exit_code = expansion_status();
			else if (failed)									exit_code = assignment_fatal();
			else if (redirect_failed)							exit_code = 1;
			else if (substitutions != command_substitutions())	exit_code = shell.exit_code;
			redirect_restore(&undo);
			return (exit_code);
		}

	#pragma endregion

#pragma endregion

#pragma region "Keyword"

	static void word_copies_free(t_word *word) {
		while (word) {
			t_word *next = word->next;
			free(word);
			word = next;
		}
	}

	// Las copias de las palabras de un comando con set -k. Comparten el texto con el árbol
	static void keyword_free(void *data) {
		t_node *copy = data;

		word_copies_free(copy->simple.assigns);
		word_copies_free(copy->simple.words);
		copy->simple.assigns = NULL;
		copy->simple.words = NULL;
	}

	static int is_keyword_word(const t_node *node, const t_word *word) {
		return (word != node->simple.words && (word->flags & TOKEN_FLAG_KEYWORD));
	}

	// Con set -k, como bash: nombre=valor en cualquier lugar del comando, no solo delante, es una
	// asignación para su entorno, también en los argumentos de declare y compañía (declare x=1
	// lista las variables). Se separan en una copia del nodo, con copias de las palabras, sin
	// tocar el árbol.
	// Devuelve 0 si no hay nada que mover
	static int keyword_split(const t_node *node, t_node *copy) {
		int found = 0;
		for (const t_word *word = node->simple.words; word; word = word->next)
			if (is_keyword_word(node, word)) found = 1;
		if (!found) return (0);

		*copy = *node;
		copy->simple.words = NULL;
		copy->simple.assigns = NULL;
		t_word **words_tail = &copy->simple.words;
		t_word **assigns_tail = &copy->simple.assigns;

		// Primero las asignaciones de delante, después las del resto, en su orden
		for (const t_word *word = node->simple.assigns; word; word = word->next) {
			t_word *dup = malloc(sizeof(t_word));
			*dup = *word;
			dup->next = NULL;
			*assigns_tail = dup;
			assigns_tail = &dup->next;
		}
		for (const t_word *word = node->simple.words; word; word = word->next) {
			t_word *dup = malloc(sizeof(t_word));
			*dup = *word;
			dup->next = NULL;
			if (is_keyword_word(node, word)) {
				*assigns_tail = dup;
				assigns_tail = &dup->next;
			} else {
				*words_tail = dup;
				words_tail = &dup->next;
			}
		}
		return (1);
	}

#pragma endregion

#pragma region "Simple"

	// El siguiente comando simple es lo último que hace este hijo
	static int g_in_place;

	// Asignaciones, palabras y redirecciones. Devuelve el código de salida
	int execute_simple(const t_node *node) {
		t_command	command;
		int			exit_code = 0;
		t_node		keyword_node;
		t_cleanup	keyword_cleanup;
		int			keyword = (shell.options.keyword && keyword_split(node, &keyword_node));

		if (keyword) {
			cleanup_push(&keyword_cleanup, keyword_free, &keyword_node);
			node = &keyword_node;
		}

		shell.lineno = node->line;
		shell.command_count++;
		command_begin(&command);
		command.in_place = g_in_place;
		g_in_place = 0;
		bash_command_set(node_text(node));

		// Con extdebug, la trampa DEBUG puede saltar la orden: no se expande ni se ejecuta, y
		// el código es 0, como en bash
		int skip = 0;
		if (!command.in_place) skip = trap_run_debug();
		if (skip || executor_stopped()) {
			if (executor_stopped()) exit_code = shell.exit_code;
			command_end(&command);
			if (keyword) {
				cleanup_pop(&keyword_cleanup);
				keyword_free(&keyword_node);
			}
			return (exit_code);
		}
		command.argv = expand_argv(node->simple.words, &command.argc);

		if (!command.argv)		exit_code = expansion_status();
		else if (command.argc)	exit_code = run_command(&command, node);
		else					exit_code = run_null_command(node);

		// $_: el último argumento de la orden, cuando ya ha terminado
		if (command.argv) {
			const char *last = "";
			if (command.argc) last = command.argv[command.argc - 1];
			variable_scalar_set(shell.env, "_", last, 0, 0, 0);
			// Como bind_lastarg de bash, $_ deja de estar exportada
			t_var *underscore = variable_get(shell.env, "_", 0);
			if (underscore) underscore->flags &= ~VAR_EXPORTED;
		}

		command_end(&command);
		if (keyword) {
			cleanup_pop(&keyword_cleanup);
			keyword_free(&keyword_node);
		}
		return (exit_code);
	}

#pragma endregion

#pragma region "In Place"

	// En un hijo que termina con este comando, como el de un pipeline o un subshell: un comando
	// externo sustituye al hijo en vez de crear otro, como en bash. Un builtin se ejecuta y el
	// hijo sale con su código
	// Un builtin que falla dentro de un subshell dispara ERR (que el hijo tiene con set -E); el
	// que es un elemento de un pipeline, no, como en bash
	// La trampa tiene que estar puesta antes de ejecutarlo, como en execute_simple_status
	void execute_simple_in_place(const t_node *node, int err_trap) {
		if (!trap_is_set(TRAP_ERR)) err_trap = 0;
		g_in_place = 1;
		shell.exit_code = execute_simple(node);
		if (err_trap && shell.exit_code && !executor_ignoring_errors() && !executor_stopped()) trap_run_err();
		child_exit(shell.exit_code);
	}

#pragma endregion

#pragma region "Argv"

	// command: un builtin o un fichero, sin buscar funciones. Los fallos de un builtin especial
	// no terminan el shell. El argv sigue siendo de quien llama
	static int execute_argv_run(int argc, char **argv, int flags);

	int execute_argv(int argc, char **argv, int flags) {
		if (argc <= 0 || !argv || !argv[0]) return (0);

		// Lo que ejecuta command ya no es el builtin: sus errores siguen gnu_errfmt
		int outer_running = shell.builtin_running;
		shell.builtin_running = 0;
		int exit_code = execute_argv_run(argc, argv, flags);
		shell.builtin_running = outer_running;
		return (exit_code);
	}

	static int execute_argv_run(int argc, char **argv, int flags) {

		const t_builtin *builtin = find_builtin(argv[0]);
		if (builtin) return (run_builtin(builtin, argc, argv, 0));

		t_command command;
		command_begin(&command);
		for (int i = 0; i < argc; ++i)
			command.text = ft_strjoin_sep(command.text, (i) ? " " : "", argv[i], J_FREE_VAL_1);

		int exit_code = run_external(&command, argv, NULL, flags);
		command_end(&command);
		return (exit_code);
	}

#pragma endregion
