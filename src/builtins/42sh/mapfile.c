#pragma region "Includes"

	#include "executor/assign.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "internal/trap.h"
	#include "parser/lexer.h"
	#include "parser/parser.h"
	#include "terminal/input.h"
	#include "terminal/terminal.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

	#include <errno.h>
	#include <fcntl.h>
	#include <limits.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Readarray"

		#pragma region "Help"

			int bt_readarray_help(int format, int no_print) {
				char *name = "readarray";
				char *syntax = "readarray [-d delim] [-n count] [-O origin] [-s count] [-t] [-u fd] [-C callback] [-c quantum] [array]";
				char *description = "Read lines from a file into an array variable.";
				char *msg = "    A synonym for `mapfile'.  See `help mapfile'.\n";

				if (!no_print) print(STDOUT_FILENO, NULL, P_RESET);

				if (format == HELP_SYNTAX) {
					print(STDOUT_FILENO, ft_strjoin(name, ": ", 0),   P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(syntax, "\n", 0), P_FREE_JOIN);
				}

				if (format == HELP_DESCRIPTION) {
					print(STDOUT_FILENO, ft_strjoin(name, " - ", 0),       P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(description, "\n", 0), P_FREE_JOIN);
				}

				if (format == HELP_NORMAL) {
					print(STDOUT_FILENO, ft_strjoin(name, ": ", 0),                      P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(syntax, "\n", 0),                    P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", 0), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(msg, "\n", 0),                       P_FREE_JOIN);
				}

				if (format == HELP_MANPAGE) {
					print(STDOUT_FILENO, "NAME\n",                                       P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", name, " - ", 0),         P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(description, "\n\n", 0),             P_FREE_JOIN);
					print(STDOUT_FILENO, "SYNOPSYS\n",                                   P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", syntax, "\n\n", 0),      P_FREE_JOIN);
					print(STDOUT_FILENO, "DESCRIPTION\n",                                P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", 0), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(msg, "\n\n", 0),                     P_FREE_JOIN);
					print(STDOUT_FILENO, "SEE ALSO\n    42sh(1)\n\n",                    P_JOIN);
				}

				if (!no_print) print(STDOUT_FILENO, NULL, P_PRINT);

				return (0);
			}

		#pragma endregion

		#pragma region "Version"

			static int version_readarray() {
				char *msg =
					"readarray 1.0.\n"
					"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
					"This is free software: you are free to change and redistribute it.\n"
					"There is NO WARRANTY, to the extent permitted by law.\n\n"

					"Written by "DEVELOPER" ("LOGIN42").\n";

				print(STDOUT_FILENO, msg, P_RESET_PRINT);

				return (0);
			}

		#pragma endregion

	#pragma endregion

	#pragma region "Declare"

		#pragma region "Help"

			int bt_mapfile_help(int format, int no_print) {
				char *name = "mapfile";
				char *syntax = "mapfile [-d delim] [-n count] [-O origin] [-s count] [-t] [-u fd] [-C callback] [-c quantum] [array]";
				char *description = "Read lines from the standard input into an indexed array variable.";
				char *msg =
					"    Read lines from the standard input into the indexed array variable ARRAY, or\n"
					"    from file descriptor FD if the -u option is supplied.  The variable MAPFILE\n"
					"    is the default ARRAY.\n\n"

					"    Options:\n"
					"      -d delim       use DELIM to terminate lines, instead of newline\n"
					"      -n count       copy at most COUNT lines.  If COUNT is 0, all lines are copied\n"
					"      -O origin      begin assigning to ARRAY at index ORIGIN.  The default index is 0\n"
					"      -s count       discard the first COUNT lines read\n"
					"      -t             remove a trailing DELIM from each line read (default newline)\n"
					"      -u fd          read lines from file descriptor FD instead of the standard input\n"
					"      -C callback    evaluate CALLBACK each time QUANTUM lines are read\n"
					"      -c quantum     specify the number of lines read between each call to CALLBACK\n\n"

					"    Arguments:\n"
					"      ARRAY          array variable name to use for file data\n\n"

					"    If -C is supplied without -c, the default quantum is 5000.  When\n"
					"    CALLBACK is evaluated, it is supplied the index of the next array\n"
					"    element to be assigned and the line to be assigned to that element\n"
					"    as additional arguments.\n\n"

					"    If not supplied with an explicit origin, mapfile will clear ARRAY before\n"
					"    assigning to it.\n\n"

					"    Exit Status:\n"
					"      Returns success unless an invalid option is given or ARRAY is readonly or\n"
					"      not an indexed array.\n";

				if (!no_print) print(STDOUT_FILENO, NULL, P_RESET);

				if (format == HELP_SYNTAX) {
					print(STDOUT_FILENO, ft_strjoin(name, ": ", 0),   P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(syntax, "\n", 0), P_FREE_JOIN);
				}

				if (format == HELP_DESCRIPTION) {
					print(STDOUT_FILENO, ft_strjoin(name, " - ", 0),       P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(description, "\n", 0), P_FREE_JOIN);
				}

				if (format == HELP_NORMAL) {
					print(STDOUT_FILENO, ft_strjoin(name, ": ", 0),                      P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(syntax, "\n", 0),                    P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", 0), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(msg, "\n", 0),                       P_FREE_JOIN);
				}

				if (format == HELP_MANPAGE) {
					print(STDOUT_FILENO, "NAME\n",                                       P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", name, " - ", 0),         P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(description, "\n\n", 0),             P_FREE_JOIN);
					print(STDOUT_FILENO, "SYNOPSYS\n",                                   P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", syntax, "\n\n", 0),      P_FREE_JOIN);
					print(STDOUT_FILENO, "DESCRIPTION\n",                                P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", 0), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(msg, "\n\n", 0),                     P_FREE_JOIN);
					print(STDOUT_FILENO, "SEE ALSO\n    42sh(1)\n\n",                    P_JOIN);
				}

				if (!no_print) print(STDOUT_FILENO, NULL, P_PRINT);

				return (0);
			}

		#pragma endregion

		#pragma region "Version"

			static int version() {
				char *msg =
					"mapfile 1.0.\n"
					"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
					"This is free software: you are free to change and redistribute it.\n"
					"There is NO WARRANTY, to the extent permitted by law.\n\n"

					"Written by "DEVELOPER" ("LOGIN42").\n";

				print(STDOUT_FILENO, msg, P_RESET_PRINT);

				return (0);
			}

		#pragma endregion

	#pragma endregion

#pragma endregion

#pragma region "Variables"

	#define MAPFILE_USAGE	"[-d delim] [-n count] [-O origin] [-s count] [-t] [-u fd] [-C callback] [-c quantum] [array]"

	// Las opciones de una llamada
	typedef struct s_mapfile {
		const char	*builtin;		// mapfile o readarray, para los errores
		int			fd;
		int			delim;
		long		count;			// -n: 0 es sin límite
		long		origin;			// -O
		int			has_origin;		// con -O el array no se vacía
		long		skip;			// -s
		int			chop;			// -t
		const char	*callback;		// -C
		long		quantum;		// -c
	} t_mapfile;

	// Lo que vive en el heap mientras se lee. La llamada de -C puede no volver, como un exit,
	// así que va a la pila de limpieza
	typedef struct s_mapfile_state {
		t_text		line;
		char		*target;
		char		buffer[4096];
		size_t		pos, len;
		int			buffered;		// se lee por bloques: un fichero normal, o sin -n, que lo lee todo
		int			seekable;
	} t_mapfile_state;

#pragma endregion

#pragma region "Options"

	// Un número como los de legal_number de bash: blancos alrededor y signo
	static int parse_long(const char *text, long *number) {
		char *end = NULL;

		while (isspace((unsigned char)*text)) text++;
		if (!*text) return (0);
		errno = 0;
		*number = strtol(text, &end, 10);
		if (end == text || errno == ERANGE) return (0);
		while (isspace((unsigned char)*end)) end++;
		return (*end == '\0');
	}

	static int parse_mapfile_options(t_parse_result *result, t_mapfile *opts) {
		for (t_opt_value *option = result->options; option; option = option->next) {
			const char	*value = option->value;
			long		number = 0;
			int			valid = 1;

			if (option->is_long) continue;
			if (option->opt != 'd' && option->opt != 'C' && option->opt != 't') valid = (parse_long(value, &number) && number >= 0);
			switch (option->opt) {
				case 't':	opts->chop = 1;								break;
				case 'd':	opts->delim = (unsigned char)value[0];		break;
				case 'C':	opts->callback = value;						break;
				case 'n':
				case 's':
					if (!valid) return (error_print("%s: %s: invalid line count", opts->builtin, value), 1);
					if (option->opt == 'n')	opts->count = number;
					else					opts->skip = number;
					break;
				case 'O':
					if (!valid) return (error_print("%s: %s: invalid array origin", opts->builtin, value), 1);
					opts->origin = number;
					opts->has_origin = 1;
					break;
				case 'c':
					if (!valid || !number) return (error_print("%s: %s: invalid callback quantum", opts->builtin, value), 1);
					opts->quantum = number;
					break;
				case 'u':
					if (!valid || number > INT_MAX) return (error_print("%s: %s: invalid file descriptor specification", opts->builtin, value), 1);
					opts->fd = (int)number;
					if (fcntl(opts->fd, F_GETFD) < 0) return (error_print("%s: %s: invalid file descriptor: %s", opts->builtin, value, strerror(errno)), 1);
					break;
			}
		}
		return (0);
	}

	static int is_identifier(const char *name) {
		if (!isalpha((unsigned char)*name) && *name != '_') return (0);
		for (const char *c = name + 1; *c; ++c) {
			if (!isalnum((unsigned char)*c) && *c != '_') return (0);
		}
		return (1);
	}

#pragma endregion

#pragma region "Input"

	// Una línea con su delimitador, si lo hay. Devuelve 0 si no queda nada que leer. Un error
	// de lectura acaba como el final, sin aviso, como en bash. Una señal que corta la lectura
	// la termina, y una trampa se ejecuta y la lectura sigue
	static int next_line(t_mapfile_state *state, const t_mapfile *opts) {
		state->line.len = 0;
		if (state->line.value) state->line.value[0] = '\0';

		while (1) {
			if (state->pos >= state->len) {
				size_t	wanted = 1;
				if (state->buffered) wanted = sizeof(state->buffer);
				ssize_t	readed = read(opts->fd, state->buffer, wanted);
				if (readed < 0 && errno == EINTR) {
					if (terminal.pending_interrupt || terminal.pending_hangup) return (0);
					if (traps_pending()) traps_run_pending();
					if (shell.exit) return (0);
					continue;
				}
				if (readed <= 0) return (state->line.len > 0);
				state->pos = 0;
				state->len = (size_t)readed;
			}

			char c = state->buffer[state->pos++];
			text_append(&state->line, &c, 1);
			if ((unsigned char)c == opts->delim) return (1);
		}
	}

	// Lo que se leyó de más de un fichero normal vuelve a su sitio, para la orden siguiente
	static void input_sync(t_mapfile_state *state, const t_mapfile *opts) {
		if (state->seekable && state->pos < state->len) lseek(opts->fd, -(off_t)(state->len - state->pos), SEEK_CUR);
		state->pos = state->len = 0;
	}

#pragma endregion

#pragma region "Callback"

	// callback índice 'línea', como run_callback de bash: la línea entre comillas simples
	static int run_callback(const char *callback, long index, const char *line) {
		t_text	command = {0};
		char	number[32];

		snprintf(number, sizeof(number), " %ld '", index);
		text_append(&command, callback, strlen(callback));
		text_append(&command, number, strlen(number));
		for (const char *c = line; *c; ++c) {
			if (*c == '\'')	text_append(&command, "'\\''", 4);
			else			text_append(&command, c, 1);
		}
		text_append(&command, "'", 1);

		char		*text = text_take(&command);
		t_cleanup	cleanup;
		if (!text) return (1);
		cleanup_push(&cleanup, free, text);
		int exit_code = run_string(text, SOURCE_EVAL);
		cleanup_pop(&cleanup);
		free(text);
		return (exit_code);
	}

#pragma endregion

#pragma region "Mapfile"

	static void state_free(void *data) {
		t_mapfile_state *state = data;

		text_free(&state->line);
		free(state->target);
		state->target = NULL;
	}

	static void release_options(void *data) {
		free_options(data);
	}

	// Las líneas de -s se descartan; después cada una va a un elemento, desde -O, hasta -n.
	// Cada -c líneas, antes de asignar, se evalúa -C. Una línea con un byte nulo se queda en
	// lo que hay antes, como en bash
	static int map_lines(t_mapfile_state *state, const t_mapfile *opts) {
		for (long skipped = 0; skipped < opts->skip; ++skipped) {
			if (!next_line(state, opts)) return (0);
		}

		long index = opts->origin;
		for (long stored = 1; next_line(state, opts); ++index, ++stored) {
			if (opts->chop && state->line.len && (unsigned char)state->line.value[state->line.len - 1] == opts->delim) {
				state->line.value[--state->line.len] = '\0';
			}
			if (opts->callback && stored % opts->quantum == 0) {
				// Un exit en la llamada termina con su código, como en eval, y un error que
				// descarta la orden también para la lectura
				int exit_code = run_callback(opts->callback, index, state->line.value);
				if (shell.exit) return (shell.exit_code);
				if (shell.discard || shell.interrupted) return (exit_code ? exit_code : 1);
			}
			if (assign_array_element(state->target, index, state->line.value)) return (1);
			if (opts->count && stored >= opts->count) break;
		}
		return (0);
	}

	int bt_mapfile(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		int		readarray = (argc && !strcmp(argv[0], "readarray"));
		char	*syntax = "mapfile " MAPFILE_USAGE;
		if (readarray) syntax = "readarray " MAPFILE_USAGE;

		t_parse_result *result = parse_options(argc, argv, "d:n:O:s:tu:C:c:", NULL, long_opts, syntax, IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help") && readarray)		return (free_options(result), bt_readarray_help(HELP_NORMAL, 0));
		if (find_long_option(result, "help"))					return (free_options(result), bt_mapfile_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version") && readarray)	return (free_options(result), version_readarray());
		if (find_long_option(result, "version"))				return (free_options(result), version());

		t_mapfile opts = { .builtin = readarray ? "readarray" : "mapfile", .fd = STDIN_FILENO, .delim = '\n', .quantum = 5000 };
		if (parse_mapfile_options(result, &opts)) return (free_options(result), 1);

		// Sobran los nombres que vengan después del primero, como en bash
		const char *name = "MAPFILE";
		if (result->argc) name = result->argv[0];
		if (!is_identifier(name)) {
			error_print("%s: `%s': not a valid identifier", opts.builtin, name);
			return (free_options(result), 1);
		}

		t_mapfile_state	state;
		t_cleanup		cleanup;
		memset(&state, 0, sizeof(state));
		state.target = assign_array_prepare(name, opts.builtin, !opts.has_origin);
		if (!state.target) return (free_options(result), 1);

		state.seekable = (!isatty(opts.fd) && lseek(opts.fd, 0, SEEK_CUR) >= 0);
		state.buffered = (state.seekable || !opts.count);

		// Las opciones viven mientras se lee: -C apunta dentro de ellas
		t_cleanup options_cleanup;
		cleanup_push(&options_cleanup, release_options, result);
		cleanup_push(&cleanup, state_free, &state);
		int ret = map_lines(&state, &opts);
		input_sync(&state, &opts);
		cleanup_pop(&cleanup);
		cleanup_pop(&options_cleanup);
		state_free(&state);
		return (free_options(result), ret);
	}

#pragma endregion
