#pragma region "Includes"

	#include "executor/executor.h"
	#include "executor/assign.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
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
		t_cleanup	cleanup;
	} t_command;

	static void command_release(void *data) {
		t_command *command = data;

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

		shell.builtin_failed = 0;
		int exit_code = builtin->execute(argc, argv);
		if (exit_code == -1) exit_code = shell.exit_code;

		if (special && shell.builtin_failed && shell.options.posix && shell.mode != MD_INTERACTIVE && !executor_ignoring_errors())
			shell.exit = 1;
		shell.builtin_failed = outer_failed;

		return (exit_code);
	}

#pragma endregion

#pragma region "External"

	// Busca el fichero, crea el hijo y espera a que termine. command->text tiene que estar
	// relleno para los mensajes de una muerte por señal
	static int run_external(t_command *command, char **argv, int flags) {
		command->path = command_search(argv[0], flags);
		if (!command->path) {
			error_print("%s: command not found", argv[0]);
			return (127);
		}

		command->envp = variable_to_array(shell.env);
		if (!command->envp) {
			error_print("%s: cannot export the environment", argv[0]);
			return (1);
		}

		pid_t pid = spawn();
		if (pid < 0) return (1);
		if (pid == 0) exec_file(command->path, argv, command->envp);

		return (wait_child(pid, command->text));
	}

#pragma endregion

#pragma region "Autocd"

	// shopt -s autocd: en modo interactivo, un directorio solo es cd directorio
	static int is_autocd(const char *name) {
		if (!shell.options.autocd || shell.mode != MD_INTERACTIVE) return (0);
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
			if (!shell.options.posix || shell.mode == MD_INTERACTIVE) {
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
		if (special && shell.options.posix)	failed = assign_permanent(assigns);
		else								failed = assign_temporary(assigns, &command->saved);

		if (!failed || !shell.options.posix) return (0);
		if (special)	*exit_code = assignment_fatal();
		else			shell.discard = DISCARD_COMMAND;
		return (1);
	}

#pragma endregion

#pragma region "Run"

	static int run_command(t_command *command, const t_node *node) {
		const t_builtin	*builtin = find_builtin(command->argv[0]);
		int				special = (builtin && builtin->special);
		int				exit_code = 0;

		exit_code = 1;
		if (apply_assignments(command, node->simple.assigns, special, &exit_code)) {
			restore_temporary(&command->saved);
			return (exit_code);
		}

		if (builtin)							exit_code = run_builtin(builtin, command->argc, command->argv, special);
		else if (is_autocd(command->argv[0]))	exit_code = run_autocd(command->argv[0]);
		else {
			command->text = command_text(node);
			exit_code = run_external(command, command->argv, SEARCH_DEFAULT);
		}

		restore_temporary(&command->saved);
		return (exit_code);
	}

#pragma endregion

#pragma region "Simple"

	// Asignaciones, palabras y, desde la etapa 2, redirecciones. Sin palabras, las asignaciones
	// se quedan en el shell, y una que falla termina un shell no interactivo, como en bash.
	// Devuelve el código de salida
	int execute_simple(const t_node *node) {
		t_command	command;
		int			exit_code = 0;

		shell.lineno = node->line;
		command_begin(&command);
		command.argv = words_to_argv(node->simple.words, &command.argc);

		if (command.argc) exit_code = run_command(&command, node);
		else if (assign_permanent(node->simple.assigns)) exit_code = assignment_fatal();

		command_end(&command);
		return (exit_code);
	}

#pragma endregion

#pragma region "Argv"

	// command: un builtin o un fichero, sin buscar funciones. Los fallos de un builtin especial
	// no terminan el shell. El argv sigue siendo de quien llama
	int execute_argv(int argc, char **argv, int flags) {
		if (argc <= 0 || !argv || !argv[0]) return (0);

		const t_builtin *builtin = find_builtin(argv[0]);
		if (builtin) return (run_builtin(builtin, argc, argv, 0));

		t_command command;
		command_begin(&command);
		for (int i = 0; i < argc; ++i)
			command.text = ft_strjoin_sep(command.text, (i) ? " " : "", argv[i], J_FREE_VAL_1);

		int exit_code = run_external(&command, argv, flags);
		command_end(&command);
		return (exit_code);
	}

#pragma endregion
