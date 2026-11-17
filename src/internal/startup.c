#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "terminal/readinput/prompt.h"
	#include "terminal/input.h"
	#include "internal/cleanup.h"
	#include "expansion/expansion.h"

	#include <errno.h>

	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>
	#include <unistd.h>

#pragma endregion

// Argumentos de arranque, como los de bash: opciones de una letra con - y +, -o y -O con
// su nombre, opciones largas con -- y los operandos que quedan detrás. Las opciones de set
// se aplican al final, después de los valores por defecto del modo interactivo, para que
// 42sh +H o 42sh -o vi ganen a esos valores

#pragma region "Variables"

	// Una opción de set o de shopt pedida en la línea de órdenes, pendiente de aplicar
	typedef struct s_pending_option {
		char		letter;					// opción de una letra, o 0 si va por nombre
		const char	*name;					// nombre de -o o -O
		int			type;					// O_SET o O_SHOPT
		int			value;
	} t_pending_option;

	typedef struct s_arguments {
		int					argc;
		const char			**argv;
		int					index;			// argumento que se está leyendo
		int					use_command;	// -c
		t_pending_option	*pending;
		int					pending_count;
	} t_arguments;

#pragma endregion

#pragma region "Messages"

	#pragma region "Usage"

		static void print_usage(int fd) {
			char letters[64];

			options_letters(letters, sizeof(letters));
			dprintf(fd,
				"Usage:\t%s [GNU long option] [option] ...\n"
				"\t%s [GNU long option] [option] script-file ...\n"
				"GNU long options:\n"
				"\t--debug\n"
				"\t--debugger\n"
				"\t--dump-po-strings\n"
				"\t--dump-strings\n"
				"\t--help\n"
				"\t--init-file\n"
				"\t--login\n"
				"\t--noediting\n"
				"\t--noprofile\n"
				"\t--norc\n"
				"\t--posix\n"
				"\t--pretty-print\n"
				"\t--rcfile\n"
				"\t--restricted\n"
				"\t--verbose\n"
				"\t--version\n"
				"Shell options:\n"
				"\t-ilrsD or -c command or -O shopt_option\t\t(invocation only)\n"
				"\t-%s or -o option\n",
				PROYECTNAME, PROYECTNAME, letters);
		}

	#pragma endregion

	#pragma region "Version"

		static void print_version(void) {
			printf(
				PROYECTNAME ", version " VERSION "\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"
				"Written by " DEVELOPER " (" LOGIN42 ").\n");
		}

	#pragma endregion

	#pragma region "Help"

		static void print_help(void) {
			printf(PROYECTNAME ", version " VERSION "\n");
			fflush(stdout);
			print_usage(STDOUT_FILENO);
			printf(
				"Type `" PROYECTNAME " -c \"help set\"' for more information about shell options.\n"
				"Type `" PROYECTNAME " -c help' for more information about shell builtin commands.\n");
		}

	#pragma endregion

	#pragma region "Exit"

		// Termina el arranque con el código dado. Con un error, después del mensaje va el uso
		static void finish(t_arguments *arguments, int code, int usage) {
			if (usage) print_usage(STDERR_FILENO);
			fflush(stdout);
			free(arguments->pending);
			exit_error(E_END, code, NULL, NULL, EE_FREE_NONE, EE_EXIT);
		}

		// Opción de una letra desconocida. Un carácter multibyte se muestra entero, no su primer byte
		static void invalid_short_option(t_arguments *arguments, char sign, const char *option) {
			int length = mblen(option, MB_CUR_MAX);

			if (length < 1) length = 1;
			dprintf(STDERR_FILENO, "%s: %c%.*s: invalid option\n", PROYECTNAME, sign, length, option);
			finish(arguments, 2, 1);
		}

	#pragma endregion

#pragma endregion

#pragma region "Options"

	#pragma region "Pending"

		static void add_pending(t_arguments *arguments, char letter, const char *name, int type, int value) {
			t_pending_option *option = &arguments->pending[arguments->pending_count++];

			option->letter = letter;
			option->name = name;
			option->type = type;
			option->value = value;
		}

		static void apply_pending(t_arguments *arguments) {
			for (int i = 0; i < arguments->pending_count; ++i) {
				const t_pending_option *option = &arguments->pending[i];

				// -n al arrancar vale también en modo interactivo, como en bash: set -n no
				if (option->letter == 'n' || (option->name && !strcmp(option->name, "noexec"))) {
					shell.options.noexec = option->value;
				} else if (option->letter) {
					option_set_char(option->letter, option->value);
				} else if (option_set(option->name, option->value, option->type)) {
					const char *kind = "option name";
					if (option->type == O_SHOPT) kind = "shell option name";
					dprintf(STDERR_FILENO, "%s: %s: invalid %s\n", PROYECTNAME, option->name, kind);
					finish(arguments, 2, 0);
				}
			}
		}

	#pragma endregion

	#pragma region "Long"

		// Opción larga con un argumento detrás, como --rcfile fichero
		static const char *long_argument(t_arguments *arguments, const char *option) {
			if (arguments->index + 1 >= arguments->argc) {
				dprintf(STDERR_FILENO, "%s: %s: option requires an argument\n", PROYECTNAME, option);
				finish(arguments, 2, 0);
			}
			return (arguments->argv[++arguments->index]);
		}

		static void long_option(t_arguments *arguments) {
			const char *option = arguments->argv[arguments->index];

			if (!strcmp(option, "--help"))							{ print_help(); finish(arguments, 0, 0); }
			else if (!strcmp(option, "--version"))					{ print_version(); finish(arguments, 0, 0); }
			else if (!strcmp(option, "--login"))					shell.login_shell = shell.options.login_shell = 1;
			else if (!strcmp(option, "--norc"))						shell.startup.norc = 1;
			else if (!strcmp(option, "--noprofile"))				shell.startup.noprofile = 1;
			else if (!strcmp(option, "--rcfile") || !strcmp(option, "--init-file"))
																	shell.startup.rcfile = long_argument(arguments, option);
			else if (!strcmp(option, "--posix"))					add_pending(arguments, 0, "posix", O_SET, 1);
			else if (!strcmp(option, "--verbose"))					add_pending(arguments, 'v', NULL, O_SET, 1);
			else if (!strcmp(option, "--noediting"))				shell.startup.noediting = 1;
			else if (!strcmp(option, "--restricted"))				shell.startup.restricted = 1;
			// --debug: bash la acepta y no hace nada con ella
			else if (!strcmp(option, "--debug"))					;
			else if (!strcmp(option, "--debugger"))					shell.startup.debugger = 1;
			else if (!strcmp(option, "--dump-strings"))				shell.startup.dump_strings = 1;
			else if (!strcmp(option, "--dump-po-strings"))			shell.startup.dump_strings = shell.startup.dump_po = 1;
			else if (!strcmp(option, "--pretty-print"))				shell.startup.pretty_print = 1;
			else {
				dprintf(STDERR_FILENO, "%s: %s: invalid option\n", PROYECTNAME, option);
				finish(arguments, 2, 1);
			}
			arguments->index++;
		}

	#pragma endregion

	#pragma region "Short"

		// -o y -O llevan el nombre en el argumento siguiente. Sin él, -o lista las opciones
		// de set y +o las escribe como órdenes, igual que set; lo mismo -O y +O con shopt
		static void named_option(t_arguments *arguments, char letter, int value) {
			int type = O_SET;

			if (letter == 'O') type = O_SHOPT;
			if (arguments->index + 1 >= arguments->argc) {
				options_print(type, !value, 0, -1);
				return;
			}
			add_pending(arguments, 0, arguments->argv[++arguments->index], type, value);
		}

		static void short_options(t_arguments *arguments) {
			const char	*cluster = arguments->argv[arguments->index];
			const char	sign = cluster[0];
			const int	value = (sign == '-');

			for (const char *option = cluster + 1; *option; ++option) {
				const char letter = *option;

				// Como en bash: +c es -c, +i deshace un -i anterior, y +l y +s no hacen nada. POSIX
				// recoge la forma con + en la sinopsis de sh: sh +i +m script
				if (letter == 'c')					arguments->use_command = 1;
				else if (letter == 'i')				shell.startup.interactive = value;
				else if (value && letter == 's')	shell.startup.read_stdin = 1;
				else if (value && letter == 'l')	shell.login_shell = shell.options.login_shell = 1;
				else if (letter == 's' || letter == 'l')	;
				else if (value && letter == 'r')	shell.startup.restricted = 1;
				// -D y +D, como en bash
				else if (letter == 'D')				shell.startup.dump_strings = 1;
				// +r solo puede deshacer un -r anterior, y eso no se puede, como en bash
				else if (letter == 'r' && shell.startup.restricted)	invalid_short_option(arguments, sign, option);
				else if (letter == 'r')				;
				else if (letter == 'o' || letter == 'O') named_option(arguments, letter, value);
				else if (option_get_char(letter) != -1)	add_pending(arguments, letter, NULL, O_SET, value);
				else invalid_short_option(arguments, sign, option);
			}
			arguments->index++;
		}

	#pragma endregion

#pragma endregion

#pragma region "Operands"

	// Lo que queda detrás de las opciones: con -c, la orden, $0 y los parámetros; con un
	// script, el fichero y los parámetros; con -s o sin operandos, solo los parámetros
	static void take_operands(t_arguments *arguments) {
		const char	**operands = arguments->argv + arguments->index;
		int			count = arguments->argc - arguments->index;

		if (arguments->use_command) {
			if (!count) {
				free(arguments->pending);
				exit_error(E_START_ARGS, 2, "-c", NULL, EE_FREE_NONE, EE_EXIT);
			}
			shell.startup.command = operands[0];
			operands++;
			count--;
			if (count) {
				shell.env->argv0 = operands[0];
				shell.message_name = operands[0];
				operands++;
				count--;
			}
		} else if (!shell.startup.read_stdin && count) {
			shell.startup.script = operands[0];
			shell.env->argv0 = operands[0];
			operands++;
			count--;
		}
		positional_params_set(shell.env, count, (char **)operands);
	}

#pragma endregion

#pragma region "Mode"

	// Interactivo si no hay orden ni script y stdin y stderr son terminales, o con -i
	static void choose_mode(void) {
		// BASH_EXECUTION_STRING es la orden de -c, como en bash
		if (shell.startup.command) {
			shell.mode = MD_ARGUMENT;
			variable_scalar_set(shell.env, "BASH_EXECUTION_STRING", shell.startup.command, 0, VAR_NONE, 0);
			shell.error = 0;
		}
		else if (shell.startup.script)	shell.mode = MD_FILE;
		else if (shell.startup.interactive || (isatty(STDIN_FILENO) && isatty(STDERR_FILENO)))
										shell.mode = MD_INTERACTIVE;
		else							shell.mode = MD_STDIN;

		// Con -i y -c o un script también es interactivo, como en bash, aunque no lea con el
		// editor ni use el historial
		shell.interactive = (shell.startup.interactive || shell.mode == MD_INTERACTIVE);
		if (shell.interactive) option_set("expand_aliases", 1, O_SHOPT);
		if (shell.mode != MD_INTERACTIVE) return;
		option_set("emacs", 1, O_SET);
		option_set("history", 1, O_SET);
		option_set("histexpand", 1, O_SET);
		option_set("expand_aliases", 1, O_SHOPT);
	}

#pragma endregion

#pragma region "Parse"

	// Dentro de emacs, como bash: INSIDE_EMACS, o en los más antiguos EMACS=t o EMACS con
	// " (term:". En M-x shell (TERM=dumb) o con TERM=emacs no hay edición; dentro de emacs, los
	// errores van con el formato de GNU (gnu_errfmt), y en su terminal (eterm) cada prompt le
	// dice el directorio actual
	static void emacs_detect(void) {
		if (!shell.interactive) return;

		const char	*term = variable_scalar_get(shell.env, "TERM");
		const char	*emacs = variable_scalar_get(shell.env, "EMACS");
		const char	*inside = variable_scalar_get(shell.env, "INSIDE_EMACS");
		int			in_emacs = 0, emacs_term = 0;
		shell.error = 0;

		if (inside) {
			emacs_term = (strstr(inside, ",term:") != NULL);
			in_emacs = 1;
		} else if (emacs) {
			emacs_term = (strstr(emacs, " (term:") != NULL);
			in_emacs = (emacs_term || !strcmp(emacs, "t"));
		}

		if (term && (!strcmp(term, "emacs") || (in_emacs && !strcmp(term, "dumb")))) shell.startup.noediting = 1;
		shell.under_emacs = (in_emacs || (term && !strncmp(term, "emacs", 5)));
		if (emacs_term && term && !strncmp(term, "eterm", 5)) shell.under_emacs++;
		if (shell.under_emacs) shell.options.gnu_errfmt = 1;
	}

	// Lee los argumentos de arranque, elige el modo y deja los parámetros posicionales.
	// Con --help, --version o un error, termina el shell
	int startup_parse(int argc, const char **argv) {
		t_arguments arguments = { argc, argv, 1, 0, NULL, 0 };

		shell.message_name = shell.name;
		arguments.pending = calloc(argc + 1, sizeof(t_pending_option));
		if (!arguments.pending) exit_error(E_NO_MEMORY, 1, NULL, NULL, EE_FREE_NONE, EE_EXIT);

		while (arguments.index < argc) {
			const char *argument = argv[arguments.index];

			if (!strcmp(argument, "--") || !strcmp(argument, "-")) {
				arguments.index++;
				break;
			}
			if (argument[0] == '-' && argument[1] == '-')				long_option(&arguments);
			else if ((argument[0] == '-' || argument[0] == '+') && argument[1])	short_options(&arguments);
			else break;
		}

		take_operands(&arguments);
		choose_mode();
		apply_pending(&arguments);
		free(arguments.pending);
		shell_import_environment();

		emacs_detect();

		// -D solo lee: no se ejecuta nada. --debugger activa extdebug, como -O extdebug
		if (shell.startup.dump_strings) shell.options.noexec = 1;
		if (shell.startup.debugger) option_set("extdebug", 1, O_SHOPT);
		// --pretty-print no vale en modo interactivo, como en bash, ni con -c, que se ejecuta
		if (shell.startup.pretty_print && shell.interactive) {
			dprintf(STDERR_FILENO, "%s: warning: pretty-printing mode ignored in interactive shells\n", shell.name);
			shell.startup.pretty_print = 0;
		}
		if (shell.mode == MD_ARGUMENT) shell.startup.pretty_print = 0;

		// Sin edición, el editor usa el modo tonto. Como en bash, fuera del modo interactivo
		// no hay edición aunque se pida con -o
		if (shell.startup.noediting || shell.mode != MD_INTERACTIVE) shell.options.emacs = shell.options.vi = 0;

		// PS1 y PS2 solo existen en modo interactivo
		prompt_initialize();
		return (0);
	}

#pragma endregion

#pragma region "Startup File"

	#pragma region "Login"

		// Como _maybe_execute_file de bash, un directorio con su propio mensaje
		static void startup_file_error(const char *path, int error) {
			if (error == EISDIR)	error_print("%s: is a directory", path);
			else					error_print("%s: %s", path, strerror(error));
		}

		// Un fichero de arranque, con ~/ al principio en el HOME, como maybe_execute_file de bash.
		// Devuelve 1 si no existe; si no se puede leer, avisa
		static int startup_file(const char *name) {
			char *path = NULL;
			if (!strncmp(name, "~/", 2)) {
				char *home = get_home();
				if (home) path = ft_strjoin(home, name + 1, J_FREE_VAL_1);
			}
			else path = ft_strdup(name);
			if (!path) return (1);

			t_cleanup cleanup;
			cleanup_push(&cleanup, free, path);
			int missing = 0;
			if (run_sourced(path) == -1) {
				missing = (errno == ENOENT);
				if (!missing) startup_file_error(path, errno);
			}
			cleanup_pop(&cleanup);
			free(path);
			return (missing);
		}

		// Un shell de login (-l, --login o un - delante del nombre), como bash, sea interactivo o
		// no: /etc/profile y el primero de ~/.42sh_profile, ~/.42sh_login y ~/.profile. No con
		// --noprofile, en modo POSIX ni con el usuario real y el efectivo distintos
		void startup_profile(void) {
			if (!shell.login_shell || shell.startup.noprofile || shell.options.posix || shell.running_setuid) return;

			startup_file("/etc/profile");
			if (shell.exit) return;
			if (startup_file("~/.42sh_profile") && !shell.exit && startup_file("~/.42sh_login") && !shell.exit) startup_file("~/.profile");
		}

		// Al salir un shell de login con exit, logout o el fin de la entrada en modo interactivo,
		// ~/.42sh_logout, una sola vez y no en un subshell, como bash_logout. $? es el de antes
		// de exit
		void startup_logout(int previous) {
			static int done;

			if (!shell.login_shell || shell.is_child || done) return;
			done = 1;

			int code = shell.exit_code;
			shell.exit = 0;
			shell.exit_code = previous;
			startup_file("~/.42sh_logout");
			if (!shell.exit) shell.exit_code = code;
			shell.exit = 1;
		}

	#pragma endregion

	#pragma region "Environment File"

		// --debugger, como start_debugger de bash: antes de la entrada (con -c, un script o fuera
		// del modo interactivo) se lee el fichero de arranque de bashdb. Si no se puede, avisa y
		// quita extdebug, con set -E y set -T
		void startup_debugger(void) {
			const char *path = "/usr/share/bashdb/bashdb-main.inc";

			if (!shell.startup.debugger || shell.running_setuid) return;
			if (shell.mode == MD_INTERACTIVE) return;

			int errexit = shell.options.errexit;
			shell.options.errexit = 0;
			int result = run_sourced(path);
			if (result == -1) {
				dprintf(STDERR_FILENO, "%s: %s: %s\n", shell.message_name, path, strerror(errno));
				dprintf(STDERR_FILENO, "%s: warning: cannot start debugger; debugging mode disabled\n", shell.message_name);
				option_set("extdebug", 0, O_SHOPT);
			}
			shell.options.errexit = (shell.options.errexit || errexit);
		}

		// $BASH_ENV en un shell no interactivo y $ENV en uno interactivo en modo POSIX, como
		// execute_env_file de bash: el valor se expande como entre comillas dobles, y si el
		// fichero no existe no se avisa. Ninguno en modo privilegiado, ni BASH_ENV en modo POSIX
		void startup_env(void) {
			if (shell.options.privileged || shell.running_setuid) return;

			const char *name = NULL;
			if (!shell.interactive && !shell.options.posix)	name = "BASH_ENV";
			if (shell.interactive && shell.options.posix)	name = "ENV";
			const char *value = (name) ? variable_scalar_get(shell.env, name) : NULL;
			shell.error = 0;
			if (!value || !*value) return;

			int		exit_code = shell.exit_code;
			char	*path = expand_text(value, strlen(value), SEGMENT_DOUBLE, 0);
			shell.exit_code = exit_code;
			shell.discard = DISCARD_NONE;
			if (!path || !*path) return (free(path));

			t_cleanup cleanup;
			cleanup_push(&cleanup, free, path);
			if (run_sourced(path) == -1 && errno != ENOENT) startup_file_error(path, errno);
			cleanup_pop(&cleanup);
			free(path);
		}

	#pragma endregion

	// Como ~/.bashrc en bash: en modo interactivo se lee ~/.42shrc, o el de --rcfile, salvo con
	// --norc. Si no existe no se avisa, como en bash. Tampoco si al arrancar el usuario o el
	// grupo real y el efectivo no coincidían
	void startup_rcfile(void) {
		if (!shell.interactive || shell.startup.norc || shell.running_setuid) return;
		// Un shell de login no lo lee, ni uno en modo POSIX, que lee $ENV, como bash
		if (shell.login_shell || shell.options.posix) return;

		char *path = NULL;
		if (shell.startup.rcfile)	path = ft_strdup(shell.startup.rcfile);
		else {
			char *home = get_home();
			if (home) path = ft_strjoin(home, "/.42shrc", J_FREE_VAL_1);
		}
		if (!path) return;

		t_cleanup cleanup;
		cleanup_push(&cleanup, free, path);
		if (run_sourced(path) == -1 && errno != ENOENT) error_print("%s: %s", path, strerror(errno));
		cleanup_pop(&cleanup);
		free(path);
	}

#pragma endregion
