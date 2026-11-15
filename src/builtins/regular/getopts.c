#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_getopts_help(int format, int no_print) {
			char *name = "getopts";
			char *syntax = "getopts optstring name [arg ...]";
			char *description = "Parse option arguments.";
			char *msg =
				"    Getopts is used by shell procedures to parse positional parameters\n"
				"    as options.\n\n"

				"    OPTSTRING contains the option letters to be recognized; if a letter\n"
				"    is followed by a colon, the option is expected to have an argument,\n"
				"    which should be separated from it by white space.\n\n"

				"    Each time it is invoked, getopts will place the next option in the\n"
				"    shell variable $name, initializing name if it does not exist, and\n"
				"    the index of the next argument to be processed into the shell\n"
				"    variable OPTIND.  OPTIND is initialized to 1 each time the shell or\n"
				"    a shell script is invoked.  When an option requires an argument,\n"
				"    getopts places that argument into the shell variable OPTARG.\n\n"

				"    getopts reports errors in one of two ways.  If the first character\n"
				"    of OPTSTRING is a colon, getopts uses silent error reporting.  In\n"
				"    this mode, no error messages are printed.  If an invalid option is\n"
				"    seen, getopts places the option character found into OPTARG.  If a\n"
				"    required argument is not found, getopts places a ':' into NAME and\n"
				"    sets OPTARG to the option character found.  If getopts is not in\n"
				"    silent mode, and an invalid option is seen, getopts places '?' into\n"
				"    NAME and unsets OPTARG.  If a required argument is not found, a '?'\n"
				"    is placed in NAME, OPTARG is unset, and a diagnostic message is\n"
				"    printed.\n\n"

				"    If the shell variable OPTERR has the value 0, getopts disables the\n"
				"    printing of error messages, even if the first character of\n"
				"    OPTSTRING is not a colon.  OPTERR has the value 1 by default.\n\n"

				"    Getopts normally parses the positional parameters, but if arguments\n"
				"    are supplied as ARG values, they are parsed instead.\n\n"

				"    Exit Status:\n"
				"      Returns success if an option is found; fails if the end of options is\n"
				"      encountered or an error occurs.\n";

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
				"getopts 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "State"

	// El estado de sh_getopt de bash. Va aparte de OPTIND porque una agrupación como -ab se
	// recorre letra a letra sin que OPTIND cambie; asignar OPTIND lo reinicia (getopts_reset)
	static int	g_optind = 0;		// el siguiente argumento, como sh_optind
	static int	g_curopt = 0;		// el argumento que se está recorriendo
	static int	g_charindex = 0;	// la letra siguiente dentro de él
	static int	g_inside = 0;		// hay una agrupación a medias (nextchar de bash)
	static int	g_opterr = 1;		// OPTERR
	static int	g_binding = 0;		// getopts está asignando OPTIND: no es un reinicio

	// Como sv_optind: OPTIND vacío, sin definir, 1 o negativo empieza de nuevo
	void getopts_reset(const char *value) {
		if (g_binding) return;

		int index = 0;
		if (value && *value) index = atoi(value);
		if (index < 0 || index == 1) index = 0;
		g_optind = index;
	}

	// Como sv_opterr: sin OPTERR, los errores se avisan
	void getopts_opterr(const char *value) {
		g_opterr = (value && *value) ? atoi(value) : 1;
	}

#pragma endregion

#pragma region "Next Option"

	// Como sh_getopt de bash. Devuelve la letra, '?' o ':' en un error, o -1 al terminar.
	// optarg es NULL con una opción no válida y "" si le falta el argumento
	static int next_option(int argc, char **argv, const char *optstring, int opterr, const char **optarg, char *optopt) {
		*optarg = NULL;

		if (g_optind >= argc || g_optind < 0) {
			g_optind = argc;
			return (-1);
		}

		if (g_optind == 0) {
			g_optind = 1;
			g_inside = 0;
		}

		// Los argumentos pueden ser otros que en la llamada anterior, como en bash
		if (g_inside && (g_curopt >= argc || g_charindex > (int)ft_strlen(argv[g_curopt]))) g_inside = 0;

		if (!g_inside || !argv[g_curopt][g_charindex]) {
			if (g_optind >= argc) return (-1);

			const char *arg = argv[g_optind];

			// -- termina las opciones y se salta; - o algo que no es una opción termina sin saltarlo
			if (arg[0] == '-' && arg[1] == '-' && !arg[2]) {
				g_optind++;
				return (-1);
			}
			if (arg[0] != '-' || !arg[1]) return (-1);

			g_curopt = g_optind;
			g_charindex = 1;
			g_inside = 1;
		}

		const char *arg = argv[g_curopt];
		char c = arg[g_charindex++];
		const char *found = strchr(optstring, c);
		*optopt = c;

		// OPTIND avanza al empezar la última letra del argumento
		if (!arg[g_charindex]) {
			g_optind++;
			g_inside = 0;
		}

		if (!found || c == ':') {
			if (opterr) dprintf(STDERR_FILENO, "%s: illegal option -- %c\n", argv[0], c);
			return ('?');
		}

		if (found[1] == ':') {
			if (g_inside && arg[g_charindex]) {
				*optarg = arg + g_charindex;
				g_optind++;
			} else if (g_optind == argc) {
				if (opterr) dprintf(STDERR_FILENO, "%s: option requires an argument -- %c\n", argv[0], c);
				*optarg = "";
				c = (optstring[0] == ':') ? ':' : '?';
			} else *optarg = argv[g_optind++];
			g_inside = 0;
		}

		return (c);
	}

#pragma endregion

#pragma region "Bind"

	// Como getopts_bind_variable: 2 si la variable es de solo lectura
	static int bind_name(const char *name, const char *value) {
		if (variable_validate(name)) {
			shell.error = 0;
			error_print("getopts: `%s': not a valid identifier", name);
			return (1);
		}

		if (variable_scalar_set(shell.env, name, value, 0, VAR_NONE, 0)) {
			int readonly = (shell.error == E_VAR_READONLY);
			shell.error = 0;
			if (readonly) {
				error_print("%s: readonly variable", name);
				return (2);
			}
			return (1);
		}

		return (0);
	}

	// Sin valor (una opción sin argumento), OPTARG queda declarada y vacía, como en bash
	static void bind_optarg(const char *value) {
		if (!value) {
			t_var *var = variable_get(shell.env, "OPTARG", 1);
			if (var && !(var->flags & VAR_READONLY) && !(var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE))) {
				free(var->data.scalar);
				var->data.scalar = NULL;
				return;
			}
		}

		if (variable_scalar_set(shell.env, "OPTARG", value, 0, VAR_NONE, 0) && shell.error == E_VAR_READONLY)
			error_print("OPTARG: readonly variable");
		shell.error = 0;
	}

#pragma endregion

#pragma region "GetOpts"

	// Como getopts_builtin y dogetopts de bash
	int bt_getopts(int argc, char **argv) {
		if (argc > 1 && !strcmp(argv[1], "--help"))		return (bt_getopts_help(HELP_NORMAL, 0));
		if (argc > 1 && !strcmp(argv[1], "--version"))	return (version());

		int first = 1;
		if (argc > 1 && !strcmp(argv[1], "--")) first = 2;
		else if (argc > 1 && argv[1][0] == '-' && argv[1][1]) {
			error_print("getopts: -%c: invalid option", argv[1][1]);
			dprintf(STDERR_FILENO, "getopts: usage: getopts optstring name [arg ...]\n");
			shell.builtin_failed = 1;
			return (2);
		}

		if (argc - first < 2) {
			dprintf(STDERR_FILENO, "getopts: usage: getopts optstring name [arg ...]\n");
			shell.builtin_failed = 1;
			return (2);
		}

		const char	*optstring = argv[first];
		const char	*name = argv[first + 1];
		int			special_error = (optstring[0] == ':');
		int			opterr = (special_error) ? 0 : g_opterr;
		if (special_error) optstring++;

		// Sin OPTIND (unset o una local recién declarada) se empieza de nuevo
		const char *current = variable_scalar_get(shell.env, "OPTIND");
		if (!current || !*current) g_optind = 0;

		// Los argumentos de después del nombre, o si no hay, los posicionales. En los dos casos
		// el primero es $0, que es el que sale en los avisos
		int		count = argc - first - 2;
		char	**params = (count) ? argv + first + 2 : shell.env->argv;
		if (!count) count = shell.env->argc;

		char **list = calloc(count + 2, sizeof(char *));
		if (!list) return (exit_error(E_NO_MEMORY, 1, "getopts", NULL, EE_FREE_NONE, EE_RETURN), 1);
		list[0] = (char *)shell.env->argv0;
		for (int i = 0; i < count; ++i) list[i + 1] = params[i];

		const char	*optarg = NULL;
		char		optopt = '?';
		int			ret = next_option(count + 1, list, optstring, opterr, &optarg, &optopt);
		free(list);

		char number[32];
		snprintf(number, sizeof(number), "%d", g_optind);
		g_binding = 1;
		variable_scalar_set(shell.env, "OPTIND", number, 0, VAR_NONE, 0);
		g_binding = 0;
		shell.error = 0;

		if (ret == -1) {
			variable_unset(shell.env, "OPTARG", 0);
			bind_name(name, "?");
			return (1);
		}

		char letter[2] = {optopt, '\0'};

		// Una opción no válida, o una a la que le falta el argumento
		if (ret == '?' || ret == ':') {
			int missing = (optarg != NULL);
			if (special_error) {
				ret = bind_name(name, (missing) ? ":" : "?");
				bind_optarg(letter);
			} else {
				ret = bind_name(name, "?");
				variable_unset(shell.env, "OPTARG", 0);
			}
			return (ret);
		}

		bind_optarg(optarg);
		letter[0] = (char)ret;
		return (bind_name(name, letter));
	}

#pragma endregion
