#pragma region "Includes"

	#include "executor/assign.h"
	#include "executor/executor.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "internal/trap.h"
	#include "parser/lexer.h"
	#include "terminal/terminal.h"
	#include "terminal/readinput/prompt.h"
	#include "terminal/readinput/readinput.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

	#include <errno.h>
	#include <fcntl.h>
	#include <limits.h>
	#include <poll.h>
	#include <termios.h>
	#include <time.h>
	#include <wchar.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_read_help(int format, int no_print) {
			char *name = "read";
			char *syntax = "read [-ers] [-a array] [-d delim] [-i text] [-n nchars] [-N nchars] [-p prompt] [-t timeout] [-u fd] [name ...]";
			char *description = "Read a line from the standard input and split it into fields.";
			char *msg =
				"    Reads a single line from the standard input, or from file descriptor FD\n"
				"    if the -u option is supplied.  The line is split into fields as with word\n"
				"    splitting, and the first word is assigned to the first NAME, the second\n"
				"    word to the second NAME, and so on, with any leftover words assigned to\n"
				"    the last NAME.  Only the characters found in $IFS are recognized as word\n"
				"    delimiters. By default, the backslash character escapes delimiter characters\n"
				"    and newline.\n\n"

				"    If no NAMEs are supplied, the line read is stored in the REPLY variable.\n\n"

				"    Options:\n"
				"      -a array   assign the words read to sequential indices of the array\n"
				"                 variable ARRAY, starting at zero\n"
				"      -d delim   continue until the first character of DELIM is read, rather\n"
				"                 than newline\n"
				"      -e         use Readline to obtain the line\n"
				"      -i text    use TEXT as the initial text for Readline\n"
				"      -n nchars  return after reading NCHARS characters rather than waiting\n"
				"                 for a newline, but honor a delimiter if fewer than\n"
				"                 NCHARS characters are read before the delimiter\n"
				"      -N nchars  return only after reading exactly NCHARS characters, unless\n"
				"                 EOF is encountered or read times out, ignoring any\n"
				"                 delimiter\n"
				"      -p prompt  output the string PROMPT without a trailing newline before\n"
				"                 attempting to read\n"
				"      -r         do not allow backslashes to escape any characters\n"
				"      -s         do not echo input coming from a terminal\n"
				"      -t timeout time out and return failure if a complete line of\n"
				"                 input is not read within TIMEOUT seconds.  The value of the\n"
				"                 TMOUT variable is the default timeout.  TIMEOUT may be a\n"
				"                 fractional number.  If TIMEOUT is 0, read returns\n"
				"                 immediately, without trying to read any data, returning\n"
				"                 success only if input is available on the specified\n"
				"                 file descriptor.  The exit status is greater than 128\n"
				"                 if the timeout is exceeded\n"
				"      -u fd      read from file descriptor FD instead of the standard input\n\n"

				"    Exit Status:\n"
				"      The return code is zero, unless end-of-file is encountered, read times out\n"
				"      (in which case it's greater than 128), a variable assignment error occurs,\n"
				"      or an invalid file descriptor is supplied as the argument to -u.\n";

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
				"read 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Variables"

	#define READ_USAGE		"read [-ers] [-a array] [-d delim] [-i text] [-n nchars] [-N nchars] [-p prompt] [-t timeout] [-u fd] [name ...]"
	#define READ_TIMEOUT	(128 + SIGALRM)
	#define READ_MAX_SECONDS	1000000000000LL

	// Las opciones de una llamada
	typedef struct s_read {
		int				fd;
		int				delim;			// el byte que termina la línea; -1 con -N
		int				raw;			// -r
		int				silent;			// -s
		int				edit;			// -e, si la entrada es el terminal
		const char		*initial;		// -i
		const char		*prompt;		// -p
		const char		*array;			// -a
		long			nchars;			// -n o -N; -1 sin límite
		int				exact;			// -N
		int				timed;			// -t o TMOUT
		long long		timeout_us;
		struct timespec	deadline;
	} t_read;

	// Lo leído. quoted lleva un byte por cada byte de line: 1 si iba detrás de una barra y no
	// separa campos
	typedef struct s_read_input {
		t_text			line;
		t_text			quoted;
		char			buffer[4096];
		size_t			pos, len;
		int				seekable;		// un fichero normal: se lee por bloques y se devuelve lo que sobra
		char			*edited;		// -e: la línea del editor, que se entrega con un salto detrás
		size_t			edited_pos;
		int				edited_eof;
		const char		*edit_prompt;
		int				fd;
		int				restore;		// el terminal se ha cambiado y hay que dejarlo como estaba
		struct termios	saved;
	} t_read_input;

	// Cómo termina la lectura: el código de salida, y si hay que asignar lo leído
	typedef struct s_result {
		int				code;
		int				assign;
	} t_result;

#pragma endregion

#pragma region "Options"

	#pragma region "Numbers"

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

		// Un tiempo como el de uparsetime de bash: dígitos con una parte decimal opcional, sin
		// blancos, signo ni exponente. Hasta microsegundos
		static int parse_timeout(const char *text, long long *microseconds) {
			long long	seconds = 0;
			long long	fraction = 0;
			int			digits = 0;

			// Un tiempo enorme se queda en el máximo, como si no hubiera límite
			for (; isdigit((unsigned char)*text); ++text) {
				if (seconds < READ_MAX_SECONDS) seconds = seconds * 10 + (*text - '0');
			}
			if (seconds > READ_MAX_SECONDS) seconds = READ_MAX_SECONDS;
			if (*text == '.') {
				for (++text; isdigit((unsigned char)*text); ++text) {
					if (digits < 6) fraction = fraction * 10 + (*text - '0');
					digits += (digits < 6);
				}
			}
			if (*text) return (0);
			while (digits++ < 6) fraction *= 10;
			*microseconds = seconds * 1000000 + fraction;
			return (1);
		}

	#pragma endregion

	#pragma region "Parse"

		// Las opciones en orden, como bash: la última de cada una manda y el primer valor que no
		// vale da el error. Devuelve 0, o 1 con el error avisado
		static int parse_read_options(t_parse_result *result, t_read *opts) {
			for (t_opt_value *option = result->options; option; option = option->next) {
				const char	*value = option->value;
				long		number = 0;

				if (option->is_long) continue;
				switch (option->opt) {
					case 'r':	opts->raw = 1;						break;
					case 's':	opts->silent = 1;					break;
					case 'e':	opts->edit = 1;						break;
					case 'a':	opts->array = value;				break;
					case 'i':	opts->initial = value;				break;
					case 'p':	opts->prompt = value;				break;
					case 'd':	opts->delim = (unsigned char)value[0];	break;
					case 'n':
					case 'N':
						if (!parse_long(value, &number) || number < 0) {
							error_print("read: %s: %s", value, executor_number_error(value));
							return (1);
						}
						opts->nchars = number;
						opts->exact = (option->opt == 'N');
						break;
					case 't':
						if (!parse_timeout(value, &opts->timeout_us)) {
							error_print("read: %s: invalid timeout specification", value);
							return (1);
						}
						opts->timed = 1;
						break;
					case 'u':
						if (!parse_long(value, &number) || number < 0 || number > INT_MAX) {
							error_print("read: %s: invalid file descriptor specification", value);
							return (1);
						}
						opts->fd = (int)number;
						if (fcntl(opts->fd, F_GETFD) < 0) {
							error_print("read: %s: invalid file descriptor: %s", value, strerror(errno));
							return (1);
						}
						break;
				}
			}

			// -N no tiene delimitador: lee justo esos caracteres
			if (opts->exact) opts->delim = -1;
			return (0);
		}

	#pragma endregion

	#pragma region "Names"

		static int is_identifier(const char *name, size_t len) {
			if (!len || (!isalpha((unsigned char)*name) && *name != '_')) return (0);
			for (size_t i = 1; i < len; ++i) {
				if (!isalnum((unsigned char)name[i]) && name[i] != '_') return (0);
			}
			return (1);
		}

		// Un nombre o un elemento de array, como legal_identifier y valid_array_reference de bash:
		// nombre[índice], con un índice no vacío y el corchete que lo cierra al final
		static int valid_name(const char *name) {
			const char *bracket = strchr(name, '[');

			if (!bracket) return (is_identifier(name, strlen(name)));
			if (!is_identifier(name, bracket - name)) return (0);

			int			depth = 0;
			const char	*close = bracket;
			for (; *close; ++close) {
				if (*close == '[') depth++;
				if (*close == ']' && --depth == 0) break;
			}
			return (*close == ']' && !close[1] && close > bracket + 1);
		}

	#pragma endregion

#pragma endregion

#pragma region "Terminal"

	// Con el terminal, -s quita el eco y -n o -N el modo canónico, para devolver en cuanto
	// llegan los caracteres. Devuelve 1 si ha cambiado algo que hay que restaurar
	static int terminal_prepare(const t_read *opts, struct termios *saved) {
		if (opts->edit || (!opts->silent && opts->nchars < 0) || !isatty(opts->fd)) return (0);
		if (tcgetattr(opts->fd, saved)) return (0);

		struct termios changed = *saved;
		if (opts->silent) changed.c_lflag &= ~(ECHO | ECHOK | ECHONL);
		if (opts->nchars >= 0) {
			changed.c_lflag &= ~ICANON;
			changed.c_cc[VMIN] = 1;
			changed.c_cc[VTIME] = 0;
		}
		tcsetattr(opts->fd, TCSADRAIN, &changed);
		return (1);
	}

	// Escribe un prompt en stderr sin los marcadores \001 y \002
	static void prompt_write(const char *prompt) {
		for (const char *c = prompt; c && *c; ++c) {
			if (*c != '\001' && *c != '\002') write(STDERR_FILENO, c, 1);
		}
	}

	// La barra y el salto de línea siguen en otra línea: un shell interactivo que lee del
	// terminal muestra PS2, como bash
	static const char *continuation_prompt(const t_read *opts) {
		if (shell.mode != MD_INTERACTIVE || opts->raw || !isatty(opts->fd)) return (NULL);
		prompt_set(PS2, NULL);
		return (prompt_PS2);
	}

#pragma endregion

#pragma region "Input"

	#pragma region "Timeout"

		static void deadline_start(t_read *opts) {
			clock_gettime(CLOCK_MONOTONIC, &opts->deadline);
			long long seconds = opts->timeout_us / 1000000;
			long long nanoseconds = opts->deadline.tv_nsec + (opts->timeout_us % 1000000) * 1000;
			if (seconds > LLONG_MAX / 2) seconds = LLONG_MAX / 2;
			opts->deadline.tv_sec += seconds + nanoseconds / 1000000000;
			opts->deadline.tv_nsec = nanoseconds % 1000000000;
		}

		// Los milisegundos que quedan, redondeados hacia arriba, o 0 si ya se ha pasado
		static int remaining_ms(const t_read *opts) {
			struct timespec now;

			clock_gettime(CLOCK_MONOTONIC, &now);
			long long seconds = (long long)opts->deadline.tv_sec - now.tv_sec;
			long long nanoseconds = (long long)opts->deadline.tv_nsec - now.tv_nsec;
			if (seconds > INT_MAX / 1000 - 1) return (INT_MAX);
			long long total = seconds * 1000000000LL + nanoseconds;
			if (total <= 0) return (0);
			return ((int)((total + 999999) / 1000000));
		}

	#pragma endregion

	#pragma region "Interrupted"

		// Una señal ha cortado la espera. Un SIGINT sin trampa o un SIGHUP terminan la lectura
		// con 128+n y el punto seguro de después decide si se corta la línea o se termina. Una
		// trampa se ejecuta y la lectura sigue, como en bash, salvo que haya hecho exit
		static int interrupted(void) {
			if (terminal.pending_interrupt)	return (128 + SIGINT);
			if (terminal.pending_hangup)	return (128 + SIGHUP);
			if (traps_pending()) {
				int sig = traps_run_pending();
				if (shell.exit) return (128 + sig);
			}
			return (0);
		}

	#pragma endregion

	#pragma region "Edited"

		// -e: los bytes de la línea del editor, con un salto de línea detrás. Al acabarse se pide
		// otra, como cuando la barra del final sigue en la línea siguiente
		static int edited_byte(t_read_input *in, const t_read *opts, unsigned char *c, t_result *result) {
			if (in->edited_eof) return (0);
			if (in->edited && in->edited_pos > strlen(in->edited)) {
				free(in->edited);
				in->edited = NULL;
			}
			if (!in->edited) {
				in->edited = readinput_line(in->edit_prompt ? in->edit_prompt : "", in->edited_pos ? NULL : opts->initial);
				in->edited_pos = 0;
				in->edit_prompt = continuation_prompt(opts);
				if (terminal.signal == SIGINT) {
					terminal.signal = 0;
					free(in->edited);
					in->edited = NULL;
					in->edited_eof = 1;
					if (shell.mode == MD_INTERACTIVE)	shell.interrupted = 1;
					else								terminal.pending_interrupt = 1;
					result->code = 128 + SIGINT;
					result->assign = 0;
					return (-1);
				}
				if (!in->edited) {
					in->edited_eof = 1;
					return (0);
				}
				in->edited_pos = 0;
			}
			*c = (unsigned char)in->edited[in->edited_pos];
			if (!in->edited[in->edited_pos]) *c = '\n';
			in->edited_pos++;
			return (1);
		}

	#pragma endregion

	#pragma region "Byte"

		// El siguiente byte. Devuelve 1, 0 en el final de la entrada o -1 si la lectura termina
		// por otra cosa, con el código en result
		static int next_byte(t_read_input *in, const t_read *opts, unsigned char *c, t_result *result) {
			if (opts->edit) return (edited_byte(in, opts, c, result));

			while (in->pos >= in->len) {
				if (opts->timed) {
					int ms = remaining_ms(opts);
					if (!ms) {
						result->code = READ_TIMEOUT;
						return (-1);
					}

					struct pollfd poll_fd = { .fd = opts->fd, .events = POLLIN, .revents = 0 };
					int ready = poll(&poll_fd, 1, ms);
					if (ready < 0 && errno == EINTR) {
						int code = interrupted();
						if (code) return (result->code = code, result->assign = 0, -1);
						continue;
					}
					if (!ready) continue;
				}

				size_t	wanted = 1;
				if (in->seekable) wanted = sizeof(in->buffer);
				ssize_t	readed = read(opts->fd, in->buffer, wanted);
				if (readed < 0 && errno == EINTR) {
					int code = interrupted();
					if (code) return (result->code = code, result->assign = 0, -1);
					continue;
				}
				if (readed < 0) {
					error_print("read: read error: %d: %s", opts->fd, strerror(errno));
					result->code = 1;
					result->assign = 0;
					return (-1);
				}
				if (!readed) return (0);
				in->pos = 0;
				in->len = (size_t)readed;
			}

			*c = (unsigned char)in->buffer[in->pos++];
			return (1);
		}

		// Lo que se leyó de más de un fichero normal vuelve a su sitio, para la orden siguiente
		static void input_sync(t_read_input *in, const t_read *opts) {
			if (in->seekable && in->pos < in->len) lseek(opts->fd, -(off_t)(in->len - in->pos), SEEK_CUR);
			in->pos = in->len = 0;
		}

	#pragma endregion

	#pragma region "Add"

		static void input_add(t_read_input *in, unsigned char c, int quoted) {
			char mark = (char)quoted;

			text_append(&in->line, (char *)&c, 1);
			text_append(&in->quoted, &mark, 1);
		}

		// Con -n y -N se cuentan caracteres: el resto de un carácter multibyte entra con su
		// primer byte
		static int input_add_rest(t_read_input *in, const t_read *opts, unsigned char first, int quoted, t_result *result) {
			if (MB_CUR_MAX <= 1 || first < 0x80) return (0);

			mbstate_t	state;
			char		bytes[MB_LEN_MAX];
			size_t		count = 1;
			bytes[0] = (char)first;

			memset(&state, 0, sizeof(state));
			while (count < MB_LEN_MAX && count < (size_t)MB_CUR_MAX && mbrlen(bytes, count, &state) == (size_t)-2) {
				unsigned char c;
				int got = next_byte(in, opts, &c, result);
				if (got <= 0) return (got);
				bytes[count++] = (char)c;
				input_add(in, c, quoted);
				memset(&state, 0, sizeof(state));
			}
			return (0);
		}

	#pragma endregion

	#pragma region "Line"

		// Lee hasta el delimitador, el final o el número de caracteres pedido. Sin -r, la barra
		// protege el carácter siguiente y con el salto de línea desaparece. Los bytes nulos se
		// descartan, salvo que sean el delimitador
		static t_result read_line(t_read_input *in, const t_read *opts) {
			t_result	result = { .code = 0, .assign = 1 };
			long		count = 0;
			int			pass_next = 0;

			if (!opts->nchars) return (result);
			while (1) {
				unsigned char	c;
				int				got = next_byte(in, opts, &c, &result);

				if (!got) result.code = 1;
				if (got <= 0) break;

				int quoted = 0;
				if (pass_next) {
					pass_next = 0;
					if (c == '\n') {
						const char *prompt = continuation_prompt(opts);
						if (prompt && !opts->edit) prompt_write(prompt);
						continue;
					}
					quoted = 1;
				}
				else if (c == '\\' && !opts->raw) {
					pass_next = 1;
					continue;
				}
				else if ((int)c == opts->delim) break;
				if (!c) continue;

				input_add(in, c, quoted);
				if (opts->nchars > 0 && input_add_rest(in, opts, c, quoted, &result) < 0) break;
				if (opts->nchars > 0 && ++count >= opts->nchars) break;
			}
			return (result);
		}

	#pragma endregion

#pragma endregion

#pragma region "Split"

	// La división en campos de get_word_from_string de bash, sobre lo leído: un byte que iba
	// detrás de una barra nunca separa
	typedef struct s_split {
		const char	*text;
		const char	*quoted;
		size_t		len;
		const char	*ifs;
	} t_split;

	static int is_space(char c) {
		return (c == ' ' || c == '\t' || c == '\n');
	}

	static int is_separator(const t_split *split, size_t i) {
		return (!split->quoted[i] && split->text[i] && strchr(split->ifs, split->text[i]));
	}

	static int is_ifs_space(const t_split *split, size_t i) {
		return (is_separator(split, i) && is_space(split->text[i]));
	}

	// El siguiente campo desde *i: deja en start y end sus límites y avanza *i hasta el
	// siguiente, con el separador y los blancos de IFS que lo rodean. Devuelve 0 si solo
	// quedan blancos de IFS
	static int next_field(const t_split *split, size_t *i, size_t *start, size_t *end) {
		size_t pos = *i;

		while (pos < split->len && is_ifs_space(split, pos)) pos++;
		if (pos >= split->len) return (*i = pos, 0);

		*start = pos;
		while (pos < split->len && !is_separator(split, pos)) pos++;
		*end = pos;

		int space_separator = (pos < split->len && is_space(split->text[pos]));
		if (pos < split->len) pos++;
		while (pos < split->len && is_ifs_space(split, pos)) pos++;

		// Un separador que no es blanco junto a blancos de IFS es un solo separador
		if (pos < split->len && space_separator && is_separator(split, pos) && !is_space(split->text[pos])) {
			pos++;
			while (pos < split->len && is_ifs_space(split, pos)) pos++;
		}
		*i = pos;
		return (1);
	}

	// Lo que queda para el último nombre, sin los blancos de IFS del final. Si es un solo
	// campo, sin el separador que lo cierra: IFS=: con "a:" da "a", pero con "a:b:" da "a:b:"
	static void last_field(const t_split *split, size_t i, size_t *start, size_t *end) {
		t_split	trimmed = *split;

		while (trimmed.len > i && is_ifs_space(split, trimmed.len - 1)) trimmed.len--;
		*start = *end = i;
		if (i >= trimmed.len) return;

		size_t	pos = i, field_start = 0, field_end = 0;
		if (!next_field(&trimmed, &pos, &field_start, &field_end)) return;
		if (pos >= trimmed.len) {
			*start = field_start;
			*end = field_end;
			return;
		}
		*end = trimmed.len;
	}

#pragma endregion

#pragma region "Assign"

	// nombre=valor con los atributos de la variable y a través de las referencias
	static int assign_name(const char *name, const char *value, size_t len) {
		char *text = ft_strjoin(name, "=", J_FREE_NONE);
		if (!text) return (1);

		char *full = malloc(strlen(text) + len + 1);
		if (!full) return (free(text), 1);
		memcpy(full, text, strlen(text));
		memcpy(full + strlen(text), value, len);
		full[strlen(text) + len] = '\0';
		free(text);

		int flags = 0;
		if (shell.options.allexport) flags = VAR_EXPORTED;
		int failed = assign_text(full, NULL, flags, 0, 0);
		free(full);
		if (failed < 0) error_print("read: `%s': not a valid identifier", name);
		return (failed != 0);
	}

	// -a: cada campo a un elemento, desde el 0, después de vaciar el array
	static int assign_array(const t_read *opts, const t_split *split) {
		char *target = assign_array_prepare(opts->array, "read", 1);
		if (!target) return (1);

		size_t	i = 0, start = 0, end = 0;
		long	index = 0;
		int		failed = 0;
		while (!failed && next_field(split, &i, &start, &end)) {
			char *value = ft_substr(split->text, start, end - start);
			if (!value) failed = 1;
			else		failed = assign_array_element(target, index++, value);
			free(value);
		}
		free(target);
		return (failed);
	}

	// Sin nombres, la línea entera va a REPLY. Con nombres, un campo a cada uno y el resto, con
	// sus separadores, al último. Se para en el primer nombre que falla
	static int assign_fields(const t_read *opts, t_read_input *in, char **names, int count) {
		t_split split = {
			.text = in->line.value ? in->line.value : "",
			.quoted = in->quoted.value ? in->quoted.value : "",
			.len = in->line.len,
			.ifs = variable_scalar_get(shell.env, "IFS")
		};
		if (!variable_get(shell.env, "IFS", 1))	split.ifs = " \t\n";
		shell.error = 0;
		if (!split.ifs || opts->exact)			split.ifs = "";

		if (opts->array) return (assign_array(opts, &split));
		if (!count) return (assign_name("REPLY", split.text, split.len));

		size_t i = 0;
		while (i < split.len && is_ifs_space(&split, i)) i++;

		for (int n = 0; n < count; ++n) {
			size_t start = i, end = i;
			if (n == count - 1)					last_field(&split, i, &start, &end);
			else if (!next_field(&split, &i, &start, &end)) start = end = i;

			if (!valid_name(names[n])) {
				error_print("read: `%s': not a valid identifier", names[n]);
				return (1);
			}
			if (assign_name(names[n], split.text + start, end - start)) return (1);
		}
		return (0);
	}

#pragma endregion

#pragma region "Read"

	// También desde la pila de limpieza: una trampa con exit puede no volver mientras se lee
	static void input_free(void *data) {
		t_read_input *in = data;

		if (in->restore) tcsetattr(in->fd, TCSADRAIN, &in->saved);
		in->restore = 0;
		text_free(&in->line);
		text_free(&in->quoted);
		free(in->edited);
		in->edited = NULL;
	}

	// -t 0: sin leer nada, 0 si hay algo que leer o se ha llegado al final
	static int input_available(int fd) {
		struct pollfd poll_fd = { .fd = fd, .events = POLLIN, .revents = 0 };

		if (poll(&poll_fd, 1, 0) <= 0 || (poll_fd.revents & POLLNVAL)) return (1);
		return (0);
	}

	// TMOUT, si no hay -t: el mismo formato, y 0 o un valor que no vale es sin límite
	static void default_timeout(t_read *opts) {
		const char *tmout = variable_scalar_get(shell.env, "TMOUT");
		long long	microseconds = 0;

		if (opts->timed || !tmout || !parse_timeout(tmout, &microseconds) || !microseconds) return;
		opts->timed = 1;
		opts->timeout_us = microseconds;
	}

	static int read_input(t_read *opts, char **names, int count) {
		t_read_input	in;
		t_cleanup		cleanup;

		memset(&in, 0, sizeof(in));
		opts->edit = (opts->edit && opts->fd == STDIN_FILENO && isatty(STDIN_FILENO));
		if (opts->edit) in.edit_prompt = opts->prompt;
		in.seekable = (!isatty(opts->fd) && lseek(opts->fd, 0, SEEK_CUR) >= 0);
		in.fd = opts->fd;

		if (opts->timed) deadline_start(opts);
		if (opts->prompt && !opts->edit && isatty(opts->fd)) write(STDERR_FILENO, opts->prompt, strlen(opts->prompt));

		cleanup_push(&cleanup, input_free, &in);
		in.restore = terminal_prepare(opts, &in.saved);
		t_result result = read_line(&in, opts);
		if (in.restore) tcsetattr(opts->fd, TCSADRAIN, &in.saved);
		in.restore = 0;
		input_sync(&in, opts);

		if (result.assign && assign_fields(opts, &in, names, count)) result.code = 1;
		cleanup_pop(&cleanup);
		input_free(&in);
		return (result.code);
	}

	int bt_read(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "ersa:d:i:n:N:p:t:u:", NULL, long_opts, READ_USAGE, IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_read_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		t_read opts;
		memset(&opts, 0, sizeof(opts));
		opts.fd = STDIN_FILENO;
		opts.delim = '\n';
		opts.nchars = -1;
		if (parse_read_options(result, &opts)) return (free_options(result), 1);

		if (opts.timed && !opts.timeout_us) return (free_options(result), input_available(opts.fd));

		// Como bash, antes de leer solo se mira el primer nombre
		if (opts.array && !is_identifier(opts.array, strlen(opts.array))) {
			error_print("read: `%s': not a valid identifier", opts.array);
			return (free_options(result), 1);
		}
		if (!opts.array && result->argc && !valid_name(result->argv[0])) {
			error_print("read: `%s': not a valid identifier", result->argv[0]);
			return (free_options(result), 1);
		}

		default_timeout(&opts);
		int ret = read_input(&opts, result->argv, result->argc);
		return (free_options(result), ret);
	}

#pragma endregion
