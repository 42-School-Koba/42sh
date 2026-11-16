#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "parser/lexer.h"
	#include "expansion/pattern.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_help_help(int format, int no_print) {
			char *name = "help";
			char *syntax = "help [-dms] [pattern ...]";
			char *description = "Display information about builtin commands.";
			char *msg =
				"\n"
				"Displays brief summaries of builtin commands.  If PATTERN is\n"
				"specified, gives detailed help on all commands matching PATTERN,\n"
				"otherwise the list of help topics is printed.\n"
				"\n"
				"Options:\n"
				"  -d\toutput short description for each topic\n"
				"  -m\tdisplay usage in pseudo-manpage format\n"
				"  -s\toutput only a short usage synopsis for each topic matching\n"
				"\t\tPATTERN\n"
				"\n"
				"Arguments:\n"
				"  PATTERN\tPattern specifying a help topic\n"
				"\n"
				"Exit Status:\n"
				"Returns success unless PATTERN is not found or an invalid option is given.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"help 1.0.\n"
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

	#pragma region "Topics"

		// Un tema de help: un builtin o una de las palabras reservadas y temas que bash explica
		// sin ser builtins (las palabras reservadas, job_spec y variables)
		typedef struct s_help_topic {
			const char	*name;
			const char	*syntax;
			const char	*description;
			const char	*msg;
		} t_help_topic;

		typedef struct s_topic {
			const char			*name;
			t_builtin			*builtin;		// NULL en los de g_keywords
			const t_help_topic	*keyword;
		} t_topic;

		// Los textos de bash
		static const t_help_topic g_keywords[] = {
		{
			"%",
			"job_spec [&]",
			"Resume job in foreground.",
			"\n"
			"Equivalent to the JOB_SPEC argument to the `fg' command.  Resume a\n"
			"stopped or background job.  JOB_SPEC can specify either a job name\n"
			"or a job number.  Following JOB_SPEC with a `&' places the job in\n"
			"the background, as if the job specification had been supplied as an\n"
			"argument to `bg'.\n"
			"\n"
			"Exit Status:\n"
			"Returns the status of the resumed job.\n"
		},
		{
			"(( ... ))",
			"(( expression ))",
			"Evaluate arithmetic expression.",
			"\n"
			"The EXPRESSION is evaluated according to the rules for arithmetic\n"
			"evaluation.  Equivalent to `let \"EXPRESSION\"'.\n"
			"\n"
			"Exit Status:\n"
			"Returns 1 if EXPRESSION evaluates to 0; returns 0 otherwise.\n"
		},
		{
			"[[ ... ]]",
			"[[ expression ]]",
			"Execute conditional command.",
			"\n"
			"Returns a status of 0 or 1 depending on the evaluation of the conditional\n"
			"expression EXPRESSION.  Expressions are composed of the same primaries used\n"
			"by the `test' builtin, and may be combined using the following operators:\n"
			"\n"
			"  ( EXPRESSION )\tReturns the value of EXPRESSION\n"
			"  ! EXPRESSION\t\tTrue if EXPRESSION is false; else false\n"
			"  EXPR1 && EXPR2\tTrue if both EXPR1 and EXPR2 are true; else false\n"
			"  EXPR1 || EXPR2\tTrue if either EXPR1 or EXPR2 is true; else false\n"
			"\n"
			"When the `==' and `!=' operators are used, the string to the right of\n"
			"the operator is used as a pattern and pattern matching is performed.\n"
			"When the `=~' operator is used, the string to the right of the operator\n"
			"is matched as a regular expression.\n"
			"\n"
			"The && and || operators do not evaluate EXPR2 if EXPR1 is sufficient to\n"
			"determine the expression's value.\n"
			"\n"
			"Exit Status:\n"
			"0 or 1 depending on value of EXPRESSION.\n"
		},
		{
			"case",
			"case WORD in [PATTERN [| PATTERN]...) COMMANDS ;;]... esac",
			"Execute commands based on pattern matching.",
			"\n"
			"Selectively execute COMMANDS based upon WORD matching PATTERN.  The\n"
			"`|' is used to separate multiple patterns.\n"
			"\n"
			"Exit Status:\n"
			"Returns the status of the last command executed.\n"
		},
		{
			"coproc",
			"coproc [NAME] command [redirections]",
			"Create a coprocess named NAME.",
			"\n"
			"Execute COMMAND asynchronously, with the standard output and standard\n"
			"input of the command connected via a pipe to file descriptors assigned\n"
			"to indices 0 and 1 of an array variable NAME in the executing shell.\n"
			"The default NAME is \"COPROC\".\n"
			"\n"
			"Exit Status:\n"
			"The coproc command returns an exit status of 0.\n"
		},
		{
			"for",
			"for NAME [in WORDS ... ] ; do COMMANDS; done",
			"Execute commands for each member in a list.",
			"\n"
			"The `for' loop executes a sequence of commands for each member in a\n"
			"list of items.  If `in WORDS ...;' is not present, then `in \"$@\"' is\n"
			"assumed.  For each element in WORDS, NAME is set to that element, and\n"
			"the COMMANDS are executed.\n"
			"\n"
			"Exit Status:\n"
			"Returns the status of the last command executed.\n"
		},
		{
			"for ((",
			"for (( exp1; exp2; exp3 )); do COMMANDS; done",
			"Arithmetic for loop.",
			"\n"
			"Equivalent to\n"
			"\t(( EXP1 ))\n"
			"\twhile (( EXP2 )); do\n"
			"\t\tCOMMANDS\n"
			"\t\t(( EXP3 ))\n"
			"\tdone\n"
			"EXP1, EXP2, and EXP3 are arithmetic expressions.  If any expression is\n"
			"omitted, it behaves as if it evaluates to 1.\n"
			"\n"
			"Exit Status:\n"
			"Returns the status of the last command executed.\n"
		},
		{
			"function",
			"function name { COMMANDS ; } or name () { COMMANDS ; }",
			"Define shell function.",
			"\n"
			"Create a shell function named NAME.  When invoked as a simple command,\n"
			"NAME runs COMMANDs in the calling shell's context.  When NAME is invoked,\n"
			"the arguments are passed to the function as $1...$n, and the function's\n"
			"name is in $FUNCNAME.\n"
			"\n"
			"Exit Status:\n"
			"Returns success unless NAME is readonly.\n"
		},
		{
			"if",
			"if COMMANDS; then COMMANDS; [ elif COMMANDS; then COMMANDS; ]... [ else COMMANDS; ] fi",
			"Execute commands based on conditional.",
			"\n"
			"The `if COMMANDS' list is executed.  If its exit status is zero, then the\n"
			"`then COMMANDS' list is executed.  Otherwise, each `elif COMMANDS' list is\n"
			"executed in turn, and if its exit status is zero, the corresponding\n"
			"`then COMMANDS' list is executed and the if command completes.  Otherwise,\n"
			"the `else COMMANDS' list is executed, if present.  The exit status of the\n"
			"entire construct is the exit status of the last command executed, or zero\n"
			"if no condition tested true.\n"
			"\n"
			"Exit Status:\n"
			"Returns the status of the last command executed.\n"
		},
		{
			"select",
			"select NAME [in WORDS ... ;] do COMMANDS; done",
			"Select words from a list and execute commands.",
			"\n"
			"The WORDS are expanded, generating a list of words.  The\n"
			"set of expanded words is printed on the standard error, each\n"
			"preceded by a number.  If `in WORDS' is not present, `in \"$@\"'\n"
			"is assumed.  The PS3 prompt is then displayed and a line read\n"
			"from the standard input.  If the line consists of the number\n"
			"corresponding to one of the displayed words, then NAME is set\n"
			"to that word.  If the line is empty, WORDS and the prompt are\n"
			"redisplayed.  If EOF is read, the command completes.  Any other\n"
			"value read causes NAME to be set to null.  The line read is saved\n"
			"in the variable REPLY.  COMMANDS are executed after each selection\n"
			"until a break command is executed.\n"
			"\n"
			"Exit Status:\n"
			"Returns the status of the last command executed.\n"
		},
		{
			"time",
			"time [-p] pipeline",
			"Report time consumed by pipeline's execution.",
			"\n"
			"Execute PIPELINE and print a summary of the real time, user CPU time,\n"
			"and system CPU time spent executing PIPELINE when it terminates.\n"
			"\n"
			"Options:\n"
			"  -p\tprint the timing summary in the portable Posix format\n"
			"\n"
			"The value of the TIMEFORMAT variable is used as the output format.\n"
			"\n"
			"Exit Status:\n"
			"The return status is the return status of PIPELINE.\n"
		},
		{
			"until",
			"until COMMANDS; do COMMANDS-2; done",
			"Execute commands as long as a test does not succeed.",
			"\n"
			"Expand and execute COMMANDS-2 as long as the final command in COMMANDS has\n"
			"an exit status which is not zero.\n"
			"\n"
			"Exit Status:\n"
			"Returns the status of the last command executed.\n"
		},
		{
			"variables",
			"variables - Names and meanings of some shell variables",
			"Common shell variable names and usage.",
			"\n"
			"SH42_VERSION\tVersion information for this 42sh.\n"
			"CDPATH\tA colon-separated list of directories to search\n"
			"\t\tfor directories given as arguments to `cd'.\n"
			"GLOBIGNORE\tA colon-separated list of patterns describing filenames to\n"
			"\t\tbe ignored by pathname expansion.\n"
			"HISTFILE\tThe name of the file where your command history is stored.\n"
			"HISTFILESIZE\tThe maximum number of lines this file can contain.\n"
			"HISTSIZE\tThe maximum number of history lines that a running\n"
			"\t\tshell can access.\n"
			"HOME\tThe complete pathname to your login directory.\n"
			"HOSTNAME\tThe name of the current host.\n"
			"HOSTTYPE\tThe type of CPU this version of Bash is running under.\n"
			"IGNOREEOF\tControls the action of the shell on receipt of an EOF\n"
			"\t\tcharacter as the sole input.  If set, then the value\n"
			"\t\tof it is the number of EOF characters that can be seen\n"
			"\t\tin a row on an empty line before the shell will exit\n"
			"\t\t(default 10).  When unset, EOF signifies the end of input.\n"
			"MACHTYPE\tA string describing the current system Bash is running on.\n"
			"MAILCHECK\tHow often, in seconds, Bash checks for new mail.\n"
			"MAILPATH\tA colon-separated list of filenames which Bash checks\n"
			"\t\tfor new mail.\n"
			"OSTYPE\tThe version of Unix this version of Bash is running on.\n"
			"PATH\tA colon-separated list of directories to search when\n"
			"\t\tlooking for commands.\n"
			"PROMPT_COMMAND\tA command to be executed before the printing of each\n"
			"\t\tprimary prompt.\n"
			"PS1\t\tThe primary prompt string.\n"
			"PS2\t\tThe secondary prompt string.\n"
			"PWD\t\tThe full pathname of the current directory.\n"
			"SHELLOPTS\tA colon-separated list of enabled shell options.\n"
			"TERM\tThe name of the current terminal type.\n"
			"TIMEFORMAT\tThe output format for timing statistics displayed by the\n"
			"\t\t`time' reserved word.\n"
			"auto_resume\tNon-null means a command word appearing on a line by\n"
			"\t\titself is first looked for in the list of currently\n"
			"\t\tstopped jobs.  If found there, that job is foregrounded.\n"
			"\t\tA value of `exact' means that the command word must\n"
			"\t\texactly match a command in the list of stopped jobs.  A\n"
			"\t\tvalue of `substring' means that the command word must\n"
			"\t\tmatch a substring of the job.  Any other value means that\n"
			"\t\tthe command must be a prefix of a stopped job.\n"
			"histchars\tCharacters controlling history expansion and quick\n"
			"\t\tsubstitution.  The first character is the history\n"
			"\t\tsubstitution character, usually `!'.  The second is\n"
			"\t\tthe `quick substitution' character, usually `^'.  The\n"
			"\t\tthird is the `history comment' character, usually `#'.\n"
			"HISTIGNORE\tA colon-separated list of patterns used to decide which\n"
			"\t\tcommands should be saved on the history list.\n"
		},
		{
			"while",
			"while COMMANDS; do COMMANDS-2; done",
			"Execute commands as long as a test succeeds.",
			"\n"
			"Expand and execute COMMANDS-2 as long as the final command in COMMANDS has\n"
			"an exit status of zero.\n"
			"\n"
			"Exit Status:\n"
			"Returns the status of the last command executed.\n"
		},
		{
			"{ ... }",
			"{ COMMANDS ; }",
			"Group commands as a unit.",
			"\n"
			"Run a set of commands in a group.  This is one way to redirect an\n"
			"entire set of commands.\n"
			"\n"
			"Exit Status:\n"
			"Returns the status of the last command executed.\n"
		},
			{ NULL, NULL, NULL, NULL }
		};

		static int compare_topics(const void *a, const void *b) {
			return (strcmp(((const t_topic *)a)->name, ((const t_topic *)b)->name));
		}

		// Los builtins y las palabras reservadas, ordenados por nombre como la tabla de bash
		static t_topic *topics_sorted(int *count) {
			int keywords = 0;
			while (g_keywords[keywords].name) keywords++;

			*count = keywords;
			for (unsigned int index = 0; index < HASH_SIZE; index++)
				for (t_builtin *builtin = shell.builtin[index]; builtin; builtin = builtin->next)
					if (builtin->name) (*count)++;

			t_topic	*list = calloc((size_t)*count + 1, sizeof(t_topic));
			int		i = 0;
			for (unsigned int index = 0; index < HASH_SIZE; index++)
				for (t_builtin *builtin = shell.builtin[index]; builtin; builtin = builtin->next)
					if (builtin->name) list[i++] = (t_topic){ builtin->name, builtin, NULL };
			for (int k = 0; k < keywords; ++k) list[i++] = (t_topic){ g_keywords[k].name, NULL, &g_keywords[k] };
			qsort(list, (size_t)*count, sizeof(t_topic), compare_topics);
			return (list);
		}

		static void topic_show(const t_topic *topic, int format) {
			const t_help_topic *keyword = topic->keyword;

			if (topic->builtin)	topic->builtin->help(format, 1);
			else				builtin_help(format, 1, keyword->name, keyword->syntax, keyword->description, keyword->msg);
		}

		// La sintaxis de un tema, la que escribe help -s sin el nombre delante
		static char *topic_syntax(const t_topic *topic) {
			if (topic->keyword) return (ft_strdup(topic->keyword->syntax));

			print(STDOUT_FILENO, NULL, P_RESET);
			topic_show(topic, HELP_SYNTAX);

			char	*line = print_take(STDOUT_FILENO);
			if (!line) return (ft_strdup(""));
			size_t	skip = strlen(topic->name) + 2;
			if (strncmp(line, topic->name, skip - 2) || strncmp(line + skip - 2, ": ", 2)) skip = 0;
			char	*syntax = ft_strdup(line + skip);
			free(line);
			size_t	len = strlen(syntax);
			if (len && syntax[len - 1] == '\n') syntax[len - 1] = '\0';
			return (syntax);
		}

	#pragma endregion

	#pragma region "List"

		// Una columna, como dispcolumn de bash: un asterisco si está deshabilitado y la sintaxis
		// cortada con > a la anchura
		static void append_column(t_text *out, const t_topic *topic, int width) {
			char	*syntax = topic_syntax(topic);
			size_t	room = (size_t)width;
			size_t	len = strlen(syntax);

			if (topic->builtin && topic->builtin->disabled)	text_append_char(out, '*');
			else											text_append_char(out, ' ');
			// Como el strncpy de bash: con len de room - 3 o más, también sale el >
			if (len + 3 >= room) {
				text_append(out, syntax, room - 3);
				text_append_char(out, '>');
			} else text_append(out, syntax, len);
			free(syntax);
		}

		// help sin argumentos, como show_builtin_command_help de bash: dos columnas con la mitad
		// de COLUMNS cada una
		static int show_list(void) {
			t_text out = {0};
			const char *header =
				PROYECTNAME ", version " VERSION "\n"
				"These shell commands are defined internally.  Type `help' to see this list.\n"
				"Type `help name' to find out more about the function `name'.\n"
				"Use `man -k' or `info' to find out more about commands not in this list.\n"
				"\n"
				"A star (*) next to a name means that the command is disabled.\n"
				"\n";
			text_append(&out, header, strlen(header));

			long		columns = 80;
			const char	*value = variable_scalar_get(shell.env, "COLUMNS");
			if (value && *value && ft_isdigit_s(value) && atol(value) > 0) columns = atol(value);
			int width = (int)(columns / 2);
			if (width > 128) width = 128;
			if (width <= 3) width = 40;

			int		count = 0;
			t_topic	*list = topics_sorted(&count);
			int		height = (count + 1) / 2;
			for (int i = 0; i < height; ++i) {
				size_t line_start = out.len;
				append_column(&out, &list[i], width);
				if ((i << 1) >= count || i + height >= count) {
					text_append_char(&out, '\n');
					continue;
				}
				while ((int)(out.len - line_start) < width) text_append_char(&out, ' ');
				append_column(&out, &list[i + height], width - 1);
				text_append_char(&out, '\n');
			}
			free(list);

			print(STDOUT_FILENO, out.value, P_RESET_PRINT);
			text_free(&out);
			return (builtin_write_check("help", 0));
		}

	#pragma endregion

	#pragma region "Search"

		// Como help_builtin de bash: cada palabra es un nombre o un patrón, y si no coincide con
		// ninguno, el principio de un nombre (help ec es echo)
		static int show_topics(char **words, int count, int format) {
			int		topics = 0;
			t_topic	*list = topics_sorted(&topics);
			int		found = 0;
			int		flags = PATTERN_DEFAULT;
			if (shell.options.extglob) flags = PATTERN_EXTGLOB;

			print(STDOUT_FILENO, NULL, P_RESET);
			// La cabecera sale también con @(...), aunque sin extglob no sea un patrón, como bash
			if (pattern_has_magic(words[0], 1)) {
				if (count > 1)	print(STDOUT_FILENO, "Shell commands matching keywords `", P_JOIN);
				else			print(STDOUT_FILENO, "Shell commands matching keyword `", P_JOIN);
				for (int i = 0; i < count; ++i) {
					if (i) print(STDOUT_FILENO, ", ", P_JOIN);
					print(STDOUT_FILENO, words[i], P_JOIN);
				}
				print(STDOUT_FILENO, "'\n\n", P_JOIN);
			}

			for (int i = 0; i < count; ++i) {
				size_t len = strlen(words[i]);
				for (int pass = 1, this_found = 0; pass < 3 && !this_found; ++pass) {
					for (int j = 0; j < topics; ++j) {
						const char *name = list[j].name;
						int matches = !strncmp(words[i], name, len);
						if (pass == 1) matches = (!strcmp(words[i], name) || pattern_match(words[i], name, flags));
						if (!matches) continue;
						this_found = 1;
						found++;
						topic_show(&list[j], format);
					}
				}
			}
			free(list);
			print(STDOUT_FILENO, NULL, P_PRINT);

			if (!found) {
				const char *last = words[count - 1];
				error_print("help: no help topics match `%s'.  Try `help help' or `man -k %s' or `info %s'.", last, last, last);
				return (1);
			}
			return (builtin_write_check("help", 0));
		}

	#pragma endregion

	int bt_help(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "dms", NULL, long_opts, "help [-dms] [pattern ...]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_help_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		int format = HELP_NORMAL;
		if (has_option(result, 's', 0)) format = HELP_SYNTAX;
		if (has_option(result, 'm', 0)) format = HELP_MANPAGE;
		if (has_option(result, 'd', 0)) format = HELP_DESCRIPTION;

		int status = 0;
		if (!result->argc)	status = show_list();
		else				status = show_topics(result->argv, result->argc, format);
		return (free_options(result), status);
	}

#pragma endregion

// 42sh (16) + 2 alias
//
// banner
// builtin
// declare, typeset
// dirs
// disown
// enable
// help
// history
// let
// local
// logout
// mapfile, readarray
// popd
// pushd
// shopt
// suspend

// Regular (22) + 1 alias
//
// alias
// bg
// cd
// command
// echo
// false
// fc
// fg
// getopts
// hash
// jobs
// kill
// printf
// pwd
// read
// test, [
// true
// type
// ulimit
// umask
// unalias
// wait

// Special (15) + 1 alias
//
// break
// continue
// ., source
// :
// eval
// exec
// exit
// export
// readonly
// return
// set
// shift
// times
// trap
// unset

//	Total: 53 + 4 alias

// Not Implemented
//
// bind
// caller
// compgen
// complete
// compopt
