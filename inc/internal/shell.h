#pragma once

#pragma region "Includes"

	#include "internal/alias.h"
	#include "internal/builtin.h"
	#include "internal/dirs.h"
	#include "internal/error.h"
	#include "internal/hash.h"
	#include "internal/options.h"
	#include "internal/positional.h"
	#include "internal/variable.h"

#pragma endregion

#pragma region "Variables"

	#define PROYECTNAME	"42sh"
	#define VERSION		"1.0"
	#define DEVELOPER	"Kobayashi82"
	#define LOGIN42		"vzurera-"
	#define HASH_SIZE	101

	#pragma region "Enumerators"

			typedef enum e_mode {
				MD_INTERACTIVE,						// The input comes from the standard input typed by the user
				MD_NO_INTERACTIVE,					// The input comes from the shell itself
				MD_STDIN,							// The input comes from the standard input (eg. ./42sh < script)
				MD_ARGUMENT,						// The input comes from an argument (eg. ./42sh -c "command")
				MD_FILE								// The input comes from the file (eg. ./42sh script)
			} t_mode;

			// Lo que descarta un error, como el jump_to_top_level (DISCARD) de bash
			typedef enum e_discard {
				DISCARD_NONE,						// Nothing to discard
				DISCARD_COMMAND,					// The rest of the current command, at the nearest level (eval, ., -c)
				DISCARD_ASSIGN,						// Como DISCARD_COMMAND, con 2 donde bash lo deja: ${r:=x} sobre una de solo lectura
				DISCARD_TOP							// Up to the main input: ends -c, and unwinds eval and . (shift 1 2, exit 1 2)
			} t_discard;

			typedef enum e_source {
				SRC_SHELL,							// The global shell environmet
				SRC_SOURCE,							// For sourced scripts (independent positional parameters only)
				SRC_FUNCTION,						// For functions (independent positional parameters and variables)
			} t_source;

	#pragma endregion

	#pragma region "Structures"

		// Lo que piden los argumentos de arranque. Lo rellena startup_parse
		typedef struct s_startup {
			const char		*command;				// texto de -c, o NULL
			const char		*script;				// fichero del script, o NULL
			int				interactive;			// -i
			int				read_stdin;				// -s
			int				norc;					// --norc
			int				noprofile;				// --noprofile
			int				noediting;				// --noediting
			const char		*rcfile;				// --rcfile o --init-file, o NULL
			int				restricted;				// -r, --restricted o invocado como r42sh
			int				dump_strings;			// -D o --dump-strings: escribe los $"..." sin ejecutar nada
			int				dump_po;				// --dump-po-strings: lo mismo, en el formato de gettext
			int				pretty_print;			// --pretty-print: escribe las órdenes del script sin ejecutarlas
			int				debugger;				// --debugger: extdebug y el fichero de arranque de bashdb
		} t_startup;

		typedef struct s_env {
			int				argc;					// $# - Number of positional parameters
			char			**argv;					// $1, $2, ... - Positional parameters
			int				positional_changes;		// veces que set ha cambiado los posicionales, para .
			const char		*argv0;					// $0 - Shell name or script name
			t_source		sourced;				// Environment source (SRC_SHELL, SRC_SOURCE, SRC_FUNCTION)
			t_var			*variable[HASH_SIZE];	// Local variables (or global if base environment)
			struct s_env	*parent;				// Previous execution environment (NULL for base environment)
			struct s_env	*below;					// el siguiente hacia el global que puede tener variables: los de en medio están vacíos
			struct s_env	*global;				// el entorno global (NULL en el propio global)
			int				depth;					// ámbitos por debajo (0 en el global)
			int				filled;					// ha tenido alguna variable
		} t_env;

		typedef struct s_shell {
			int				interactive;			// shell interactivo (interactive_shell de bash): el modo interactivo o -i
			t_mode			mode;					// Execution mode (MD_INTERACTIVE, SRC_NON_INTERACTIVE, MD_STDIN, MD_ARGUMENT, MD_FILE)
			int				is_child;				// This process is a child of the shell (spawn)
			int				lineno;					// LINENO: line of the command being executed
			int				pid;					// Process ID of the current shell instance
			int				parent_pid;				// Parent process ID (PPID)
			int				uid, euid;				// Real user ID and effective user ID
			int				restricted;				// modo restringido (set -r), como rbash
			char			*globignore;			// GLOBIGNORE de la última asignación, o NULL
			int				running_setuid;			// al arrancar, el usuario o el grupo real y el efectivo no coincidían
			int				under_emacs;			// dentro de emacs (1), o en su terminal, eterm (2), como running_under_emacs
			int				login_shell;			// True if started as a login shell (argv[0] starts with '-' or invoked with '-l')
			int				subshell_level;			// Current subshell nesting level
			int				substitution;			// This process runs a command or process substitution (SUBSHELL_COMSUB in bash)
			int				last_background;		// $!: PID of the last background command, or 0
			int				error;					// Error code (use as my own errno)
			int				exit_code;				// Exit status of the last executed command or final shell exit status
			int				exit;					// Non-zero when the shell is requested to terminate
			int				exit_signal;			// The shell dies with this signal after cleaning up, like bash
			int				interrupted;			// Ctrl+C killed the foreground job: the rest of the line is not run
			long			command_count;			// Simple commands run, to know if exit is typed twice in a row
			char			*bash_command;			// BASH_COMMAND
			int				indirection;			// niveles de eval, . y sustitución, para set -x
			long			command_number;			// \# del prompt: las órdenes leídas en modo interactivo, desde 1
			long			exit_warned;			// command_count when exit warned about stopped jobs
			t_discard		discard;				// An error discards the rest of the current command, like bash
			int				discard_in_text;		// Recoge el descarte texto ejecutado aparte (-c, eval, ., $( )), que deja 1, como parse_and_execute de bash
			int				builtin_failed;			// The builtin failed with a usage or assignment error (POSIX mode exits on special builtins)
			int				builtin_running;	// se ejecuta el código de un builtin: sus errores no siguen gnu_errfmt
			int				keep_redirections;		// exec without a command: the redirections of the command stay
			int				loop_level;				// Loops around the running command, in the current function
			int				breaking;				// break n: loop levels left to leave
			int				continuing;				// continue n: loop levels left, the last one goes on
			int				returning;				// return: leaving the current function or sourced file
			int				source_level;			// Files being read by . or source, for return
			struct s_call	*call;					// Innermost function call (executor/function.h)
			int				call_depth;				// Function calls in progress
			int				eval_depth;				// eval in progress
			struct s_call	*eval_call;				// Call in which the innermost eval started
			char			*stack_base;			// Address near the bottom of the C stack, for the nesting guard
			long			started;				// Timestamp when the shell was started
			int				seconds;				// Elapsed time since shell start (in seconds)
			int				epoch_seconds;			// Current UNIX time in seconds since the Epoch
			float			epoch_realtime;			// High-resolution current time since the Epoch (seconds, fractional)
			const char		*name_exec;				// Command used to invoke the shell (argv[0] without leading '-' for login shells)
			const char		*name_bin;				// Binary name only (extracted after the last '/' of 'name_exec')
			const char		*name;					// Name used in messages ("42sh" or "-42sh" for login shells)
			t_dirs			dirs;					// Internal representation of the current working directory and directory stack
			t_alias			**alias;				// los alias, como la tabla aliases de bash
			unsigned int	alias_buckets;			// sus cubetas: 64, o 256... si ha crecido
			unsigned int	alias_count;			// sus entradas
			t_builtin		*builtin[HASH_SIZE];	// 
			struct s_function	*function[HASH_SIZE];	// Functions (executor/function.h)
			t_dirs			jobs;					// Template para jobs
			t_hash			**hash;					// la tabla hash de las órdenes, como hashed_filenames de bash
			unsigned int	hash_buckets;			// sus cubetas: 256, o 1024... si ha crecido
			unsigned int	hash_count;				// sus entradas
			t_options		options;				// 
			t_env			*env;					// Pointer to current execution environment
			t_startup		startup;				// Arguments of the invocation
			const char		*message_name;			// Name before ": line N" in -c and stdin: "42sh" or the $0 given to -c
			char			*argv0_assigned;		// $0 asignado con BASH_ARGV0, o NULL
		} t_shell;

	#pragma endregion

	extern t_shell shell;							// Global variable for the shell

#pragma endregion
	
#pragma region "Methods"

	int	initialize(const char **argv, const char **envp);
	int	startup_parse(int argc, const char **argv);
	void	shell_import_environment(void);
	void	shell_drop_privileges(int startup);
	void	shell_restrict(void);
	int		shell_restricted_name(void);
	void	startup_rcfile(void);
	void	startup_debugger(void);
	void	startup_profile(void);
	void	startup_env(void);
	void	startup_logout(int previous);

#pragma endregion
