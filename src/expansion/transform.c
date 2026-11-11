#pragma region "Includes"

	#include "expansion/expansion.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <ctype.h>
	#include <limits.h>
	#include <pwd.h>
	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>
	#include <time.h>
	#include <unistd.h>
	#include <wchar.h>
	#include <wctype.h>

#pragma endregion

// Transformaciones ${x@operador}, como en bash:
//	Q	el valor entrecomillado para releerlo		E	las secuencias de $'...' resueltas
//	P	el valor como un prompt						A	la asignación o el declare que lo recrea
//	a	las letras de los atributos					U u L	mayúsculas, la primera y minúsculas
//	K k	los pares clave valor de un array

#pragma region "Quote"

	#pragma region "ANSI"

		// $'...' con las secuencias de bash para lo que no se puede escribir entre comillas simples
		static char *quote_ansi(const char *value) {
			t_text out = {0};

			text_append(&out, "$'", 2);
			for (size_t i = 0; value[i]; ++i) {
				unsigned char c = (unsigned char)value[i];
				const char *escape = NULL;

				switch (c) {
					case '\a':	escape = "\\a";		break;
					case '\b':	escape = "\\b";		break;
					case 27:	escape = "\\E";		break;
					case '\f':	escape = "\\f";		break;
					case '\n':	escape = "\\n";		break;
					case '\r':	escape = "\\r";		break;
					case '\t':	escape = "\\t";		break;
					case '\v':	escape = "\\v";		break;
					case '\\':	escape = "\\\\";	break;
					case '\'':	escape = "\\'";		break;
					default:						break;
				}
				if (escape) {
					text_append(&out, escape, strlen(escape));
				} else if (c < 32 || c == 127) {
					char octal[8];
					snprintf(octal, sizeof(octal), "\\%03o", c);
					text_append(&out, octal, strlen(octal));
				}
				else text_append_char(&out, (char)c);
			}
			text_append_char(&out, '\'');

			return (text_take(&out));
		}

	#pragma endregion

	#pragma region "Quote"

		// Entre comillas simples, con '\'' para las comillas, o con $'...' si hay caracteres de control
		char *transform_quote(const char *value) {
			for (size_t i = 0; value[i]; ++i)
				if ((unsigned char)value[i] < 32 || value[i] == 127) return (quote_ansi(value));

			t_text out = {0};
			text_append_char(&out, '\'');
			for (size_t i = 0; value[i]; ++i) {
				if (value[i] == '\'')	text_append(&out, "'\\''", 4);
				else					text_append_char(&out, value[i]);
			}
			text_append_char(&out, '\'');

			return (text_take(&out));
		}

	#pragma endregion

	#pragma region "Double"

		// Entre comillas dobles, como los valores de declare -p y de @K
		static void append_double(t_text *out, const char *value) {
			text_append_char(out, '"');
			for (size_t i = 0; value[i]; ++i) {
				if (strchr("\"\\$`", value[i])) text_append_char(out, '\\');
				text_append_char(out, value[i]);
			}
			text_append_char(out, '"');
		}

	#pragma endregion

#pragma endregion

#pragma region "Escapes"

	#pragma region "Digits"

		static int digit_value(char c, int base) {
			int value = -1;

			if (isdigit((unsigned char)c))	value = c - '0';
			else if (isxdigit((unsigned char)c))	value = tolower((unsigned char)c) - 'a' + 10;
			if (value >= base) return (-1);
			return (value);
		}

		// Hasta max dígitos en la base. Devuelve cuántos se han leído
		static size_t read_number(const char *text, int base, size_t max, unsigned long *number) {
			size_t i = 0;

			*number = 0;
			while (i < max && text[i] && digit_value(text[i], base) >= 0) *number = *number * base + digit_value(text[i++], base);
			return (i);
		}

	#pragma endregion

	#pragma region "Wide"

		static void append_wide(t_text *out, unsigned long code) {
			char		buffer[MB_LEN_MAX];
			mbstate_t	state = {0};
			size_t		len = wcrtomb(buffer, (wchar_t)code, &state);

			if (len != (size_t)-1) text_append(out, buffer, len);
		}

	#pragma endregion

	#pragma region "Escapes"

		// Las secuencias de $'...': \a \b \e \E \f \n \r \t \v \\ \' \" \?, \nnn, \xHH, \uHHHH,
		// \UHHHHHHHH y \cX
		char *transform_escapes(const char *value) {
			t_text out = {0};

			for (size_t i = 0; value[i]; ++i) {
				if (value[i] != '\\' || !value[i + 1]) {
					text_append_char(&out, value[i]);
					continue;
				}

				char			c = value[++i];
				unsigned long	number = 0;
				size_t			used = 0;
				const char		*simple = strchr("abeEfnrtv\\'\"?", c);
				const char		*codes = "\a\b\033\033\f\n\r\t\v\\'\"?";

				if (simple)	text_append_char(&out, codes[simple - "abeEfnrtv\\'\"?"]);
				else if (c >= '0' && c <= '7') {
					used = read_number(value + i, 8, 3, &number);
					text_append_char(&out, (char)number);
					i += used - 1;
				}
				else if (c == 'x' && (used = read_number(value + i + 1, 16, 2, &number))) {
					text_append_char(&out, (char)number);
					i += used;
				}
				else if ((c == 'u' || c == 'U') && (used = read_number(value + i + 1, 16, (c == 'u') ? 4 : 8, &number))) {
					append_wide(&out, number);
					i += used;
				}
				else if (c == 'c' && value[i + 1]) {
					text_append_char(&out, (char)(toupper((unsigned char)value[++i]) & 0x1f));
				}
				else {
					text_append_char(&out, '\\');
					text_append_char(&out, c);
				}
			}

			return (text_take(&out));
		}

	#pragma endregion

#pragma endregion

#pragma region "Prompt"

	#pragma region "Time"

		static void append_time(t_text *out, const char *format) {
			char		buffer[128];
			time_t		now = time(NULL);
			struct tm	*local = localtime(&now);

			if (!local) return;
			size_t len = strftime(buffer, sizeof(buffer), format, local);
			text_append(out, buffer, len);
		}

	#pragma endregion

	#pragma region "Host"

		static void append_host(t_text *out, int full) {
			char host[256] = {0};

			if (gethostname(host, sizeof(host) - 1)) return;
			if (!full && strchr(host, '.')) *strchr(host, '.') = '\0';
			text_append(out, host, strlen(host));
		}

	#pragma endregion

	#pragma region "Directory"

		// \w con el directorio personal como ~, y \W solo el último componente
		static void append_directory(t_text *out, int base_only) {
			const char *pwd = variable_scalar_get(shell.env, "PWD");
			const char *home = variable_scalar_get(shell.env, "HOME");

			if (!pwd) pwd = shell.dirs.cwd;
			if (!pwd) return;

			size_t home_len = 0;
			if (home) home_len = strlen(home);
			int in_home = (home_len > 1 && !strncmp(pwd, home, home_len) && (!pwd[home_len] || pwd[home_len] == '/'));

			if (base_only) {
				if (in_home && !pwd[home_len])		text_append_char(out, '~');
				else if (!strcmp(pwd, "/"))			text_append_char(out, '/');
				else								text_append(out, strrchr(pwd, '/') + 1, strlen(strrchr(pwd, '/') + 1));
				return;
			}
			if (in_home) {
				text_append_char(out, '~');
				pwd += home_len;
			}
			text_append(out, pwd, strlen(pwd));
		}

	#pragma endregion

	#pragma region "Prompt"

		// Las secuencias de los prompts de bash que no dependen del editor
		char *transform_prompt(const char *value) {
			t_text out = {0};

			for (size_t i = 0; value[i]; ++i) {
				if (value[i] != '\\' || !value[i + 1]) {
					text_append_char(&out, value[i]);
					continue;
				}

				char			c = value[++i];
				unsigned long	number = 0;
				struct passwd	*user = NULL;

				switch (c) {
					case 'a':	text_append_char(&out, '\a');							break;
					case 'e':	text_append_char(&out, '\033');						break;
					case 'n':	text_append_char(&out, '\n');							break;
					case 'r':	text_append_char(&out, '\r');							break;
					case '\\':	text_append_char(&out, '\\');							break;
					case '$':	text_append_char(&out, (geteuid() == 0) ? '#' : '$');	break;
					case 'h':	append_host(&out, 0);									break;
					case 'H':	append_host(&out, 1);									break;
					case 'w':	append_directory(&out, 0);								break;
					case 'W':	append_directory(&out, 1);								break;
					case 's':	text_append(&out, shell.name_bin, strlen(shell.name_bin));	break;
					case 'v':
					case 'V':	text_append(&out, VERSION, strlen(VERSION));			break;
					case 'd':	append_time(&out, "%a %b %d");							break;
					case 't':	append_time(&out, "%H:%M:%S");							break;
					case 'T':	append_time(&out, "%I:%M:%S");							break;
					case '@':	append_time(&out, "%I:%M %p");							break;
					case 'A':	append_time(&out, "%H:%M");							break;
					case '[':
					case ']':															break;
					case 'u':
						user = getpwuid(getuid());
						if (user) text_append(&out, user->pw_name, strlen(user->pw_name));
						break;
					default:
						if (c >= '0' && c <= '7') {
							i += read_number(value + i, 8, 3, &number) - 1;
							text_append_char(&out, (char)number);
							break;
						}
						text_append_char(&out, '\\');
						text_append_char(&out, c);
						break;
				}
			}

			return (text_take(&out));
		}

	#pragma endregion

#pragma endregion

#pragma region "Attributes"

	// Las letras de los atributos, en el orden de bash
	static void attribute_letters(const t_var *var, char *letters) {
		size_t len = 0;

		if (var && (var->flags & VAR_ARRAY))		letters[len++] = 'a';
		if (var && (var->flags & VAR_ASSOCIATIVE))	letters[len++] = 'A';
		if (var && (var->flags & VAR_INTEGER))		letters[len++] = 'i';
		if (var && (var->flags & VAR_REFERENCE))	letters[len++] = 'n';
		if (var && (var->flags & VAR_READONLY))		letters[len++] = 'r';
		if (var && (var->flags & VAR_EXPORTED))		letters[len++] = 'x';
		letters[len] = '\0';
	}

#pragma endregion

#pragma region "Pairs"

	// Las claves y los valores de un array como (clave "valor") para @K, @k y @A
	static int array_pairs(const char *name, t_text *out, int brackets) {
		t_var *var = variable_get(shell.env, name, 1);
		if (!var || !(var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE))) return (0);

		t_value keys = {0};
		t_value values = {0};
		t_var **elements = NULL;
		int count = variable_elements(var, &elements);
		for (int i = 0; i < count; ++i) {
			value_add(&keys, elements[i]->key);
			value_add(&values, elements[i]->data.scalar);
		}
		free(elements);

		for (int i = 0; i < keys.count; ++i) {
			if (i) text_append_char(out, ' ');
			if (brackets) text_append_char(out, '[');
			text_append(out, keys.items[i], strlen(keys.items[i]));
			if (brackets)	text_append(out, "]=", 2);
			else			text_append_char(out, ' ');
			append_double(out, values.items[i]);
		}
		if (brackets && keys.count && (var->flags & VAR_ASSOCIATIVE)) text_append_char(out, ' ');

		value_free(&keys);
		value_free(&values);
		return (count + 1);
	}

#pragma endregion

#pragma region "Assignment"

	// @A: la orden que recrea la variable: nombre='valor', o declare con sus atributos
	static char *transform_assignment(const char *name, const char *subscript, const t_value *value) {
		t_var	*var = variable_get(shell.env, name, 1);
		char	letters[16];
		t_text	out = {0};

		attribute_letters(var, letters);
		int whole = (subscript && (!strcmp(subscript, "@") || !strcmp(subscript, "*")));

		if (letters[0]) {
			text_append(&out, "declare -", 9);
			text_append(&out, letters, strlen(letters));
			text_append_char(&out, ' ');
		}
		text_append(&out, name, strlen(name));

		if (whole && var && (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE))) {
			text_append(&out, "=(", 2);
			array_pairs(name, &out, 1);
			text_append_char(&out, ')');
		}
		else if (value->count) {
			char *quoted = transform_quote(value->items[0]);
			text_append_char(&out, '=');
			text_append(&out, quoted, strlen(quoted));
			free(quoted);
		}

		return (text_take(&out));
	}

#pragma endregion

#pragma region "Case"

	// U, u y L, también para los atributos -u y -l de las variables
	char *transform_case(const char *value, char operator) {
		mbstate_t	state = {0};
		size_t		len = strlen(value);
		t_text		out = {0};

		for (size_t i = 0; i < len; ) {
			wchar_t	wide = 0;
			size_t	size = mbrtowc(&wide, value + i, len - i, &state);

			if (size == (size_t)-1 || size == (size_t)-2 || size == 0) {
				memset(&state, 0, sizeof(state));
				text_append_char(&out, value[i++]);
				continue;
			}

			wint_t changed = wide;
			if (operator == 'U' || (operator == 'u' && i == 0))	changed = towupper(wide);
			else if (operator == 'L')							changed = towlower(wide);
			append_wide(&out, changed);
			i += size;
		}

		return (text_take(&out));
	}

#pragma endregion

#pragma region "Apply"

	#pragma region "Replace"

		// Sustituye el valor por un único resultado
		static void value_replace(t_value *value, char *result) {
			value_free(value);
			value_add(value, result);
			free(result);
		}

	#pragma endregion

	#pragma region "Apply"

		// Aplica la transformación a cada elemento, o al valor entero en A, K y k
		int transform_apply(t_value *value, const char *name, const char *subscript, char operator) {
			int whole = (subscript && (!strcmp(subscript, "@") || !strcmp(subscript, "*")));

			if (operator == 'A') {
				if (!value->count && !whole) return (0);
				value_replace(value, transform_assignment(name, subscript, value));
				return (0);
			}

			if ((operator == 'K' || operator == 'k') && whole) {
				t_text out = {0};
				if (array_pairs(name, &out, 0)) {
					int star = value->star;
					value_replace(value, text_take(&out));
					value->star = star;
					return (0);
				}
				text_free(&out);
			}

			for (int i = 0; i < value->count; ++i) {
				char *result = NULL;
				char letters[16];

				switch (operator) {
					case 'Q':
					case 'K':
					case 'k':	result = transform_quote(value->items[i]);		break;
					case 'E':	result = transform_escapes(value->items[i]);	break;
					case 'P':	result = transform_prompt(value->items[i]);		break;
					case 'a':
						attribute_letters(variable_get(shell.env, name, 1), letters);
						result = lex_strdup(letters);
						break;
					default:	result = transform_case(value->items[i], operator);	break;
				}
				free(value->items[i]);
				value->items[i] = result;
			}
			return (0);
		}

	#pragma endregion

#pragma endregion
