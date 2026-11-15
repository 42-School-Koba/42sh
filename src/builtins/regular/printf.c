#pragma region "Includes"

	#include "executor/assign.h"
	#include "executor/executor.h"
	#include "internal/shell.h"
	#include "parser/lexer.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

	#include <errno.h>
	#include <inttypes.h>
	#include <limits.h>
	#include <stdint.h>
	#include <time.h>
	#include <wchar.h>
	#include <wctype.h>

#pragma endregion

#pragma region "Variables"

	#define PRINTF_USAGE	"printf [-v var] format [arguments]"
	#define FLAGS			"#'-+ 0"		// SKIP1 de bash
	#define LENGTHS			"hjlLtz"		// los modificadores de longitud se descartan
	#define FLUSH_SIZE		65536

	// Una llamada. La salida se guarda con su longitud, porque puede llevar bytes nulos, y se
	// escribe por bloques; con -v va entera a la variable
	typedef struct s_printf {
		t_text		out;
		int			to_variable;
		int			write_failed;		// errno del primer fallo al escribir, o 0
		long long	total;				// bytes producidos, para %n
		long long	pass_start;			// total al empezar la pasada actual del formato
		char		**args;
		int			argc;
		int			next;				// el siguiente argumento por consumir
		int			conversion_error;	// un argumento no era un número: printf acaba con 1
	} t_printf;

	// Una especificación de conversión: desde el % hasta donde empiezan los modificadores
	typedef struct s_spec {
		const char	*start;
		size_t		len;
		int			has_width;			// anchura con *
		int			width;
		int			has_precision;		// precisión con *
		int			precision;			// la de *, o la que %Q impone; 0 si no hay
		const char	*precision_digits;	// la precisión escrita con dígitos, o NULL
		char		conversion;
	} t_spec;

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_printf_help(int format, int no_print) {
			char *name = "printf";
			char *syntax = "printf [-v var] format [arguments]";
			char *description = "Formats and prints ARGUMENTS under control of the FORMAT.";
			char *msg =
				"    Options:\n"
				"      -v var    assign the output to shell variable VAR rather than\n"
				"                display it on the standard output\n\n"

				"    FORMAT is a character string which contains three types of objects: plain\n"
				"    characters, which are simply copied to standard output; character escape\n"
				"    sequences, which are converted and copied to the standard output; and\n"
				"    format specifications, each of which causes printing of the next successive\n"
				"    argument.\n\n"

				"    In addition to the standard format specifications described in printf(1),\n"
				"    printf interprets:\n\n"

				"      %b        expand backslash escape sequences in the corresponding argument\n"
				"      %q        quote the argument in a way that can be reused as shell input\n"
				"      %Q        like %q, but apply any precision to the unquoted argument before\n"
				"                quoting\n"
				"      %(fmt)T   output the date-time string resulting from using FMT as a format\n"
				"                string for strftime(3)\n\n"

				"    The format is re-used as necessary to consume all of the arguments.  If\n"
				"    there are fewer arguments than the format requires,  extra format\n"
				"    specifications behave as if a zero value or null string, as appropriate,\n"
				"    had been supplied.\n\n"

				"    Exit Status:\n"
				"      Returns success unless an invalid option is given or a write or assignment\n"
				"      error occurs.\n";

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
				"printf 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Output"

	// Escribe todo lo acumulado. El primer fallo se guarda y lo demás se descarta, como el
	// error de stdout de bash, que se avisa al final
	static void output_flush(t_printf *p) {
		size_t done = 0;

		while (!p->write_failed && done < p->out.len) {
			ssize_t written = write(STDOUT_FILENO, p->out.value + done, p->out.len - done);
			if (written < 0 && errno == EINTR) continue;
			if (written < 0) p->write_failed = errno;
			else done += (size_t)written;
		}
		p->out.len = 0;
	}

	static void output(t_printf *p, const char *data, size_t len) {
		text_append(&p->out, data, len);
		p->total += (long long)len;
		if (!p->to_variable && p->out.len >= FLUSH_SIZE) output_flush(p);
	}

	static void output_char(t_printf *p, char c) {
		output(p, &c, 1);
	}

	// Espacios de relleno por bloques: una anchura puede ser enorme
	static void output_padding(t_printf *p, long count) {
		char spaces[4096];

		memset(spaces, ' ', sizeof(spaces));
		while (count > 0 && !p->write_failed) {
			size_t len = sizeof(spaces);
			if ((long)len > count) len = (size_t)count;
			output(p, spaces, len);
			count -= (long)len;
		}
	}

#pragma endregion

#pragma region "Arguments"

	#pragma region "Text"

		static const char *next_string(t_printf *p) {
			if (p->next >= p->argc) return ("");
			return (p->args[p->next++]);
		}

	#pragma endregion

	#pragma region "Numbers"

		static void invalid_number(t_printf *p, const char *arg) {
			error_print("printf: %s: %s", arg, executor_number_error(arg));
			p->conversion_error = 1;
		}

		static void out_of_range(const char *arg) {
			error_print("printf: warning: %s: %s", arg, strerror(ERANGE));
		}

		// 'c o "c: el código del carácter que sigue, multibyte si lo es
		static intmax_t char_code(const char *arg) {
			wchar_t		wc = 0;
			mbstate_t	state;

			memset(&state, 0, sizeof(state));
			size_t len = mbrtowc(&wc, arg + 1, strlen(arg + 1), &state);
			if (len != (size_t)-1 && len != (size_t)-2 && len > 0) return ((intmax_t)wc);
			return ((unsigned char)arg[1]);
		}

		static int is_char_code(const char *arg) {
			return (arg[0] == '\'' || arg[0] == '"');
		}

		// Como getintmax de bash: base 0 (0x1f, 010), basura detrás da error pero vale lo leído,
		// y fuera de rango solo avisa
		static intmax_t next_signed(t_printf *p) {
			if (p->next >= p->argc) return (0);
			const char *arg = p->args[p->next++];
			if (is_char_code(arg)) return (char_code(arg));

			char *end = NULL;
			errno = 0;
			intmax_t value = strtoimax(arg, &end, 0);
			if (*end)					invalid_number(p, arg);
			else if (errno == ERANGE)	out_of_range(arg);
			return (value);
		}

		static uintmax_t next_unsigned(t_printf *p) {
			if (p->next >= p->argc) return (0);
			const char *arg = p->args[p->next++];
			if (is_char_code(arg)) return ((uintmax_t)char_code(arg));

			char *end = NULL;
			errno = 0;
			uintmax_t value = strtoumax(arg, &end, 0);
			if (*end)					invalid_number(p, arg);
			else if (errno == ERANGE)	out_of_range(arg);
			return (value);
		}

		static long double next_float(t_printf *p) {
			if (p->next >= p->argc) return (0);
			const char *arg = p->args[p->next++];
			if (is_char_code(arg)) return ((long double)char_code(arg));

			char *end = NULL;
			errno = 0;
			long double value = strtold(arg, &end);
			if (*end)					invalid_number(p, arg);
			else if (errno == ERANGE)	out_of_range(arg);
			return (value);
		}

		// La anchura o la precisión de un *: un int, recortado con aviso. Como getint de bash,
		// el aviso nombra el argumento siguiente, y sin más argumentos ni se avisa ni se recorta
		static int next_int(t_printf *p) {
			intmax_t value = next_signed(p);

			if (p->next >= p->argc) return ((int)value);
			if (value > INT_MAX || value < INT_MIN) out_of_range(p->args[p->next]);
			if (value > INT_MAX) value = INT_MAX;
			if (value < INT_MIN) value = INT_MIN;
			return ((int)value);
		}

	#pragma endregion

#pragma endregion

#pragma region "Escapes"

	static int hex_value(char c) {
		if (isdigit((unsigned char)c)) return (c - '0');
		return (tolower((unsigned char)c) - 'a' + 10);
	}

	// Un código en UTF-8 como u32toutf8 de bash: hasta seis bytes, y nada por encima de 0x7FFFFFFF
	static size_t utf8_encode(unsigned long code, char *out) {
		size_t len = 0;

		if		(code < 0x80)		{ out[0] = (char)code; return (1); }
		else if (code < 0x800)		len = 2;
		else if (code < 0x10000)	len = 3;
		else if (code < 0x200000)	len = 4;
		else if (code < 0x4000000)	len = 5;
		else if (code < 0x80000000)	len = 6;
		else						return (0);

		static const unsigned char lead[7] = {0, 0, 0xC0, 0xE0, 0xF0, 0xF8, 0xFC};
		for (size_t i = len - 1; i > 0; --i) {
			out[i] = (char)(0x80 | (code & 0x3F));
			code >>= 6;
		}
		out[0] = (char)(lead[len] | code);

		return (len);
	}

	// Como tescape de bash: text apunta detrás de la barra. Deja en out los bytes que salen y
	// devuelve cuántos caracteres de text se consumen; 0 si la barra sale tal cual y el carácter
	// siguiente se trata como uno normal. En %b y en echo (ESCAPE_ARGUMENT y ESCAPE_ECHO), \0
	// lleva hasta tres octales más, \', \" y \? se quedan con la barra y \c (stop) corta toda la
	// salida. echo, como ansicstr, deja \x y \u sin dígitos tal cual y sin avisar
	size_t ansic_escape(const char *text, char *out, size_t *out_len, t_escape_mode mode, int *stop) {
		int			in_argument = (mode != ESCAPE_FORMAT);
		const char	*p = text;
		char		c = *p++;

		*out_len = 1;
		switch (c) {
			case 'a':	*out = '\a';	break;
			case 'b':	*out = '\b';	break;
			case 'e':
			case 'E':	*out = '\033';	break;
			case 'f':	*out = '\f';	break;
			case 'n':	*out = '\n';	break;
			case 'r':	*out = '\r';	break;
			case 't':	*out = '\t';	break;
			case 'v':	*out = '\v';	break;
			case '\\':	*out = '\\';	break;
			case '0': case '1': case '2': case '3': case '4': case '5': case '6': case '7': {
				// En echo solo \0nnn es octal
				if (mode == ESCAPE_ECHO && c != '0') {
					*out = '\\';
					return (0);
				}
				int value = c - '0';
				int more = 2 + (value == 0 && in_argument);
				for (; *p >= '0' && *p <= '7' && more--; ++p) value = value * 8 + (*p - '0');
				*out = (char)(value & 0xFF);
				break;
			}
			case 'x': {
				int value = 0, more = 2;
				for (; isxdigit((unsigned char)*p) && more--; ++p) value = value * 16 + hex_value(*p);
				if (p == text + 1) {
					if (mode != ESCAPE_ECHO) error_print("printf: missing hex digit for \\x");
					*out = '\\';
					return (0);
				}
				*out = (char)(value & 0xFF);
				break;
			}
			case 'u':
			case 'U': {
				unsigned long	value = 0;
				int				more = (c == 'u') ? 4 : 8;
				for (; isxdigit((unsigned char)*p) && more--; ++p) value = value * 16 + hex_value(*p);
				if (p == text + 1) {
					if (mode != ESCAPE_ECHO) error_print("printf: missing unicode digit for \\%c", c);
					*out = '\\';
					return (0);
				}
				*out_len = utf8_encode(value, out);
				break;
			}
			case '\'':
			case '"':
			case '?':
				if (in_argument) {
					*out = '\\';
					return (0);
				}
				*out = c;
				break;
			case 'c':
				if (in_argument) {
					*stop = 1;
					*out_len = 0;
					break;
				}
				*out = '\\';
				return (0);
			default:
				*out = '\\';
				return (0);
		}
		return ((size_t)(p - text));
	}

	// %b: el argumento con sus escapes resueltos. Puede llevar bytes nulos
	static void expand_argument(const char *arg, t_text *out, int *stop) {
		for (size_t i = 0; arg[i]; ) {
			if (arg[i] != '\\' || !arg[i + 1]) {
				text_append(out, arg + i++, 1);
				continue;
			}

			char	bytes[8];
			size_t	len = 0;
			i++;
			i += ansic_escape(arg + i, bytes, &len, ESCAPE_ARGUMENT, stop);
			if (*stop) return;
			text_append(out, bytes, len);
		}
	}

#pragma endregion

#pragma region "Quote"

	// Los caracteres que sh_backslash_quote de bash protege con una barra
	static int needs_backslash(unsigned char c) {
		return (c && strchr(" \t\n!\"$&'()*,;<>?[\\]^`{|}", c) != NULL);
	}

	// Como ansic_shouldquote: algo que no se puede imprimir, también un multibyte inválido
	int ansic_shouldquote(const char *text) {
		mbstate_t state;

		memset(&state, 0, sizeof(state));
		for (size_t i = 0; text[i]; ) {
			unsigned char c = (unsigned char)text[i];
			if (c < 0x80) {
				if (!isprint(c)) return (1);
				i++;
				continue;
			}

			wchar_t	wc = 0;
			size_t	len = mbrtowc(&wc, text + i, MB_CUR_MAX, &state);
			if (len == (size_t)-1 || len == (size_t)-2 || !len || !iswprint((wint_t)wc)) return (1);
			i += len;
		}
		return (0);
	}

	// $'...' como ansic_quote: los escapes de C, \E, y en octal lo que no se puede imprimir
	void ansic_quote(const char *text, t_text *out) {
		mbstate_t state;

		memset(&state, 0, sizeof(state));
		text_append(out, "$'", 2);
		for (size_t i = 0; text[i]; ) {
			unsigned char	c = (unsigned char)text[i];
			char			escaped = 0;

			switch (c) {
				case 033:	escaped = 'E';	break;
				case '\a':	escaped = 'a';	break;
				case '\v':	escaped = 'v';	break;
				case '\b':	escaped = 'b';	break;
				case '\f':	escaped = 'f';	break;
				case '\n':	escaped = 'n';	break;
				case '\r':	escaped = 'r';	break;
				case '\t':	escaped = 't';	break;
				case '\\':
				case '\'':	escaped = (char)c;	break;
			}
			if (escaped) {
				text_append_char(out, '\\');
				text_append_char(out, escaped);
				i++;
				continue;
			}

			size_t len = 1;
			int printable = (c < 0x80 && isprint(c));
			if (c >= 0x80) {
				wchar_t wc = 0;
				len = mbrtowc(&wc, text + i, MB_CUR_MAX, &state);
				printable = (len != (size_t)-1 && len != (size_t)-2 && len && iswprint((wint_t)wc));
				if (!printable) {
					memset(&state, 0, sizeof(state));
					len = 1;
				}
			}
			if (!printable) {
				char octal[8];
				snprintf(octal, sizeof(octal), "\\%03o", c);
				text_append(out, octal, 4);
			}
			else text_append(out, text + i, len);
			i += len;
		}
		text_append_char(out, '\'');
	}

	// Un nombre como lo muestra bash en command not found y en cd (printable_filename): con
	// $'...' si tiene algo que no se imprime. Hay que liberarlo
	char *printable_name(const char *name) {
		if (!ansic_shouldquote(name)) return (ft_strdup(name));

		t_text out = {0};
		ansic_quote(name, &out);
		return (out.value);
	}

	// %q: '' si está vacío, $'...' si hay algo que no se imprime y si no, con barras. La
	// almohadilla al principio y la tilde al principio o detrás de : o = también llevan barra
	static void quote_argument(const char *text, t_text *out) {
		if (!*text)				return (text_append(out, "''", 2));
		if (ansic_shouldquote(text))	return (ansic_quote(text, out));

		for (size_t i = 0; text[i]; ++i) {
			unsigned char	c = (unsigned char)text[i];
			int				tilde = (c == '~' && (!i || text[i - 1] == ':' || text[i - 1] == '='));
			if (needs_backslash(c) || (c == '#' && !i) || tilde) text_append_char(out, '\\');
			text_append_char(out, (char)c);
		}
	}

#pragma endregion

#pragma region "Conversions"

	#pragma region "String"

		// Como printstr de bash: el texto con la anchura y la precisión de la especificación,
		// contando bytes, también los nulos. Una precisión escrita con dígitos sube hasta la de
		// spec->precision, que es como %Q evita cortar lo entrecomillado
		static void print_string(t_printf *p, const t_spec *spec, const char *data, size_t len) {
			const char	*f = spec->start + 1;
			const char	*end = spec->start + spec->len;
			int			left = 0;
			long		width = 0, precision = -1;

			for (; f < end && strchr(FLAGS, *f); ++f) if (*f == '-') left = 1;
			if (f < end && *f == '*') {
				f++;
				width = spec->width;
				if (width < 0) {
					width = -width;
					left = 1;
				}
			} else {
				for (; f < end && isdigit((unsigned char)*f); ++f) if (width < INT_MAX) width = width * 10 + (*f - '0');
			}
			if (f < end && *f == '.') {
				f++;
				precision = 0;
				if (f < end && *f == '*') precision = spec->precision;
				else if (f < end && isdigit((unsigned char)*f)) {
					for (; f < end && isdigit((unsigned char)*f); ++f) if (precision < INT_MAX) precision = precision * 10 + (*f - '0');
					if (precision < spec->precision && spec->precision < INT_MAX) precision = spec->precision;
				}
			}

			size_t count = len;
			if (precision >= 0 && (size_t)precision < len) count = (size_t)precision;
			long pad = width - (long)count;
			if (pad < 0) pad = 0;

			if (!left) output_padding(p, pad);
			output(p, data, count);
			if (left) output_padding(p, pad);
		}

	#pragma endregion

	#pragma region "Number"

		// Los números van a snprintf con la especificación tal cual, los modificadores de
		// longitud cambiados por los de intmax_t o long double, como mklong de bash
		static void spec_format(const t_spec *spec, const char *length, char *format, size_t size) {
			snprintf(format, size, "%.*s%s%c", (int)spec->len, spec->start, length, spec->conversion);
		}

		#define FORMAT_NUMBER(p, spec, format, value)															\
			do {																								\
				int needed = 0;																					\
				if ((spec)->has_width && (spec)->has_precision)	needed = snprintf(NULL, 0, format, (spec)->width, (spec)->precision, value);	\
				else if ((spec)->has_width)						needed = snprintf(NULL, 0, format, (spec)->width, value);						\
				else if ((spec)->has_precision)					needed = snprintf(NULL, 0, format, (spec)->precision, value);					\
				else											needed = snprintf(NULL, 0, format, value);										\
				if (needed < 0) break;																			\
				/* Uno enorme hacia stdout va directo, por trozos, como en bash: sin reservarlo entero */	\
				if (!(p)->to_variable && needed > FLUSH_SIZE) {													\
					output_flush(p);																			\
					int written = 0;																			\
					if ((spec)->has_width && (spec)->has_precision)	written = dprintf(STDOUT_FILENO, format, (spec)->width, (spec)->precision, value);	\
					else if ((spec)->has_width)						written = dprintf(STDOUT_FILENO, format, (spec)->width, value);						\
					else if ((spec)->has_precision)					written = dprintf(STDOUT_FILENO, format, (spec)->precision, value);					\
					else											written = dprintf(STDOUT_FILENO, format, value);									\
					if (written < 0 && !(p)->write_failed) (p)->write_failed = errno;							\
					if (written > 0) (p)->total += written;														\
					break;																						\
				}																								\
				char *number = malloc((size_t)needed + 1);														\
				if ((spec)->has_width && (spec)->has_precision)	snprintf(number, (size_t)needed + 1, format, (spec)->width, (spec)->precision, value);	\
				else if ((spec)->has_width)						snprintf(number, (size_t)needed + 1, format, (spec)->width, value);					\
				else if ((spec)->has_precision)					snprintf(number, (size_t)needed + 1, format, (spec)->precision, value);				\
				else											snprintf(number, (size_t)needed + 1, format, value);									\
				output(p, number, (size_t)needed);																\
				free(number);																					\
			} while (0)

		// %c va a printf, que no hace caso de la precisión, con el primer byte o un nulo
		static void print_char(t_printf *p, const t_spec *spec) {
			char	format[128];
			int		value = (unsigned char)next_string(p)[0];

			spec_format(spec, "", format, sizeof(format));
			FORMAT_NUMBER(p, spec, format, value);
		}

		static void print_signed(t_printf *p, const t_spec *spec) {
			char		format[128];
			intmax_t	value = next_signed(p);

			spec_format(spec, "j", format, sizeof(format));
			FORMAT_NUMBER(p, spec, format, value);
		}

		static void print_unsigned(t_printf *p, const t_spec *spec) {
			char		format[128];
			uintmax_t	value = next_unsigned(p);

			spec_format(spec, "j", format, sizeof(format));
			FORMAT_NUMBER(p, spec, format, value);
		}

		static void print_float(t_printf *p, const t_spec *spec) {
			char		format[128];
			long double	value = next_float(p);

			spec_format(spec, "L", format, sizeof(format));
			FORMAT_NUMBER(p, spec, format, value);
		}

	#pragma endregion

	#pragma region "Time"

		// %(formato)T: el argumento son segundos desde la época, -1 ahora y -2 el arranque del
		// shell; sin argumento, ahora. Con TZ del shell, no la del entorno del proceso
		static void print_time(t_printf *p, const t_spec *spec, const char *format) {
			intmax_t	arg = -1;
			time_t		seconds = 0;
			char		buffer[1024];

			if (p->next < p->argc) arg = next_signed(p);
			if (arg == -1)		seconds = time(NULL);
			else if (arg == -2)	seconds = (time_t)shell.started;
			else				seconds = (time_t)arg;

			// Como sv_tz de bash, solo cuenta si está exportada
			t_var		*tz_var = variable_get(shell.env, "TZ", 1);
			const char	*tz = NULL;
			if (tz_var && (tz_var->flags & VAR_EXPORTED)) tz = variable_scalar_get(shell.env, "TZ");
			shell.error = 0;
			if (tz)	setenv("TZ", tz, 1);
			else	unsetenv("TZ");
			tzset();

			struct tm *tm = localtime(&seconds);
			if (!tm) {
				seconds = 0;
				tm = localtime(&seconds);
			}

			size_t len = 0;
			if (tm) len = strftime(buffer, sizeof(buffer), *format ? format : "%X", tm);
			print_string(p, spec, buffer, len);
		}

		// Lo de dentro de %( ... )T, con paréntesis anidados. Devuelve el formato, o NULL si no
		// sigue una T, con *fmt en el carácter que no vale
		static char *time_format(const char **fmt) {
			const char	*begin = *fmt + 1;
			const char	*f = begin;
			int			depth = 1;

			for (; *f; ++f) {
				if (*f == '(')	depth++;
				if (*f == ')')	depth--;
				if (!depth) break;
			}
			char *format = ft_substr(begin, 0, (int)(f - begin));
			if (*f) f++;
			*fmt = f;
			if (*f != 'T') return (free(format), NULL);
			return (format);
		}

	#pragma endregion

	#pragma region "Assign"

		// %n: lo escrito en esta pasada del formato, a la variable que da el argumento
		static int assign_count(t_printf *p) {
			const char *name = next_string(p);

			if (!*name) return (0);
			for (size_t i = 0; name[i]; ++i) {
				if ((!i && isdigit((unsigned char)name[i])) || (!isalnum((unsigned char)name[i]) && name[i] != '_')) {
					error_print("printf: `%s': not a valid identifier", name);
					return (1);
				}
			}

			char text[64];
			snprintf(text, sizeof(text), "=%lld", p->total - p->pass_start);
			char *assignment = ft_strjoin(name, text, J_FREE_NONE);
			if (!assignment) return (1);
			int failed = assign_text(assignment, NULL, 0, 0, 0);
			free(assignment);
			return (failed != 0);
		}

	#pragma endregion

	#pragma region "Quoted"

		// %q y %Q. En %Q, la precisión escrita con dígitos corta el argumento antes de
		// entrecomillarlo y lo entrecomillado no se corta; una precisión vacía sí lo deja vacío,
		// como en bash
		static void print_quoted(t_printf *p, t_spec *spec) {
			const char	*text = next_string(p);
			char		*cut = NULL;

			if (spec->conversion == 'Q' && spec->precision_digits) {
				long precision = 0;
				for (const char *d = spec->precision_digits; isdigit((unsigned char)*d); ++d) if (precision < INT_MAX) precision = precision * 10 + (*d - '0');
				spec->precision = (int)precision;
				if ((size_t)precision < strlen(text)) text = cut = ft_substr(text, 0, (int)precision);
				if (!text) text = "";
			}

			t_text quoted = {0};
			quote_argument(text, &quoted);
			if (spec->conversion == 'Q' && (long)quoted.len > spec->precision) spec->precision = (int)quoted.len;
			print_string(p, spec, quoted.value ? quoted.value : "", quoted.len);
			text_free(&quoted);
			free(cut);
		}

	#pragma endregion

#pragma endregion

#pragma region "Format"

	// Resultado de una especificación: seguir, o parar con un código
	enum e_spec_result {
		SPEC_CONTINUE,
		SPEC_FAILED,			// error: printf termina con 1
		SPEC_STOP				// \c de %b: termina con lo que llevaba
	};

	// Una especificación a partir del %, con *fmt en él. Deja *fmt en su último carácter
	static int conversion(t_printf *p, const char **fmt) {
		const char	*start = *fmt;
		const char	*f = start + 1;
		t_spec		spec = { .start = start };

		for (; *f && strchr(FLAGS, *f); ++f);
		if (*f == '*') {
			f++;
			spec.has_width = 1;
			spec.width = next_int(p);
		}
		else for (; isdigit((unsigned char)*f); ++f);
		if (*f == '.') {
			f++;
			if (*f == '*') {
				f++;
				spec.has_precision = 1;
				spec.precision = next_int(p);
			} else {
				if (*f == '-') f++;
				if (isdigit((unsigned char)*f)) spec.precision_digits = f;
				for (; isdigit((unsigned char)*f); ++f);
			}
		}
		spec.len = (size_t)(f - start);
		for (; *f && strchr(LENGTHS, *f); ++f);

		if (!*f) {
			error_print("printf: `%s': missing format character", start);
			return (SPEC_FAILED);
		}
		spec.conversion = *f;
		*fmt = f;

		switch (spec.conversion) {
			case 'c':
				print_char(p, &spec);
				break;
			case 's': {
				const char *text = next_string(p);
				print_string(p, &spec, text, strlen(text));
				break;
			}
			case 'b': {
				t_text	expanded = {0};
				int		stop = 0;
				expand_argument(next_string(p), &expanded, &stop);
				print_string(p, &spec, expanded.value ? expanded.value : "", expanded.len);
				text_free(&expanded);
				if (stop) return (SPEC_STOP);
				break;
			}
			case 'q':
			case 'Q':
				print_quoted(p, &spec);
				break;
			case '(': {
				char *format = time_format(fmt);
				if (!format) {
					error_print("printf: warning: `%c': invalid time format specification", **fmt);
					*fmt = start;
					output_char(p, '%');
					break;
				}
				print_time(p, &spec, format);
				free(format);
				break;
			}
			case 'n':
				if (assign_count(p)) return (SPEC_FAILED);
				break;
			case 'd':
			case 'i':
				print_signed(p, &spec);
				break;
			case 'o': case 'u': case 'x': case 'X':
				print_unsigned(p, &spec);
				break;
			case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case 'a': case 'A':
				print_float(p, &spec);
				break;
			default:
				error_print("printf: `%c': invalid format character", spec.conversion);
				return (SPEC_FAILED);
		}
		return (SPEC_CONTINUE);
	}

	// Una pasada del formato. En el formato, \c no corta: sale tal cual, como en bash
	static int format_pass(t_printf *p, const char *format) {
		for (const char *fmt = format; *fmt; ++fmt) {
			if (*fmt == '\\') {
				char	bytes[8];
				size_t	len = 0;
				int		stop = 0;
				fmt += ansic_escape(fmt + 1, bytes, &len, ESCAPE_FORMAT, &stop);
				output(p, bytes, len);
				continue;
			}
			if (*fmt != '%') {
				output_char(p, *fmt);
				continue;
			}
			if (fmt[1] == '%') {
				output_char(p, '%');
				fmt++;
				continue;
			}

			int result = conversion(p, &fmt);
			if (result != SPEC_CONTINUE) return (result);
		}
		return (SPEC_CONTINUE);
	}

#pragma endregion

#pragma region "Printf"

	// -v: un nombre o un elemento de array
	static int valid_variable(const char *name) {
		const char *bracket = strchr(name, '[');
		size_t		len = bracket ? (size_t)(bracket - name) : strlen(name);

		if (!len || (!isalpha((unsigned char)*name) && *name != '_')) return (0);
		for (size_t i = 1; i < len; ++i) {
			if (!isalnum((unsigned char)name[i]) && name[i] != '_') return (0);
		}
		if (!bracket) return (1);
		size_t end = strlen(name);
		return (end > len + 2 && name[end - 1] == ']');
	}

	// Como PRETURN de bash: lo producido va a la variable o se termina de escribir, y un fallo
	// al escribir se avisa y da 1
	static int finish(t_printf *p, const char *variable, int code) {
		if (variable) {
			char *assignment = ft_strjoin(variable, "=", J_FREE_NONE);
			if (assignment) assignment = ft_strjoin(assignment, p->out.value ? p->out.value : "", J_FREE_VAL_1);
			int failed = (!assignment || assign_text(assignment, NULL, 0, 0, 0) != 0);
			free(assignment);
			text_free(&p->out);
			if (failed) return (1);
			return (code);
		}

		output_flush(p);
		text_free(&p->out);
		if (p->write_failed) {
			error_print("printf: write error: %s", strerror(p->write_failed));
			return (1);
		}
		return (code);
	}

	int bt_printf(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "v:", NULL, long_opts, PRINTF_USAGE, IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_printf_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		const char *variable = NULL;
		if (has_option(result, 'v', 0)) variable = get_option_value(result, 'v', 0);
		if (variable && !valid_variable(variable)) {
			error_print("printf: `%s': not a valid identifier", variable);
			return (free_options(result), 2);
		}
		if (!result->argc) {
			print(STDERR_FILENO, "printf: usage: " PRINTF_USAGE "\n", P_RESET_PRINT);
			shell.builtin_failed = 1;
			return (free_options(result), 2);
		}

		t_printf p;
		memset(&p, 0, sizeof(p));
		p.to_variable = (variable != NULL);
		p.args = result->argv + 1;
		p.argc = result->argc - 1;

		// El formato se repite mientras queden argumentos y los consuma. Con \c de %b se
		// termina con 0 aunque algún número no valiera, como en bash
		int code = 0;
		int status = SPEC_CONTINUE;
		do {
			int consumed = p.next;
			p.pass_start = p.total;
			status = format_pass(&p, result->argv[0]);
			if (status == SPEC_FAILED)	code = 1;
			if (status != SPEC_CONTINUE || p.next == consumed) break;
		} while (p.next < p.argc);

		if (p.conversion_error && status != SPEC_STOP) code = 1;
		code = finish(&p, variable, code);
		return (free_options(result), code);
	}

#pragma endregion
