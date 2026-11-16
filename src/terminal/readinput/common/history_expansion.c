#pragma region "Includes"

	#include "terminal/readinput/history.h"
	#include "internal/shell.h"
	#include "parser/lexer.h"
	#include "utils/utils.h"

	#include <limits.h>

#pragma endregion

#pragma region "Variables"

	// La expansión del historial de bash, que es la de readline (histexpand.c) con la función de
	// bash que la inhibe (bash_history_inhibit_expansion). Los nombres de los errores y el orden
	// de las comprobaciones siguen a los de readline

	#define WORD_DELIMITERS		" \t\n;&()|<>"
	#define QUOTE_CHARACTERS	"\"'`"
	#define EVENT_DELIMITERS	"^$*%-"
	#define SEARCH_DELIMITERS	";&()|<>"
	#define NO_EXPAND_CHARS		" \t\n\r="
	#define SLASHIFY_IN_QUOTES	"\\`\"$"

	enum e_hist_error { EVENT_NOT_FOUND, BAD_WORD_SPEC, SUBST_FAILED, BAD_MODIFIER, NO_PREV_SUBST };

	// histchars: el de la expansión (!), el de la sustitución rápida (^) y el de los comentarios (#)
	static char	g_expansion_char = '!';
	static char	g_subst_char = '^';
	static char	g_comment_char = '\0';		// '#' desde history_histchars_init

	// bash_initialize_history (modo interactivo o set -H): desde entonces las comillas simples
	// protegen y ;&()|<> cierran el texto de !texto. Antes, como readline sin bash
	static int	g_initialized;

	// Lo último que se buscó con !?texto?, la palabra donde se encontró (para %) y la última
	// sustitución de :s, que :& repite
	static char	*g_search_string;
	static char	*g_search_match;
	static char	*g_subst_lhs;
	static char	*g_subst_rhs;

	// La marca de un designador de palabra que no existe
	static char	g_bad_word;

	static int is_member(int c, const char *set) {
		return (c && strchr(set, c) != NULL);
	}

#pragma endregion

#pragma region "Histchars"

	// histchars cambia los tres caracteres, como sv_histchars de bash: sin la variable, los de
	// siempre; vacía, sin expansión; los que falten se quedan como estaban
	void history_histchars_set(const char *value) {
		if (!value) {
			g_expansion_char = '!';
			g_subst_char = '^';
			g_comment_char = '#';
			return;
		}
		g_expansion_char = value[0];
		if (!value[0] || !value[1]) return;
		g_subst_char = value[1];
		if (value[2]) g_comment_char = value[2];
	}

	// Como bash_initialize_history: el modo interactivo y set -H leen histchars, y desde
	// entonces # es el carácter de los comentarios
	void history_histchars_init(void) {
		g_initialized = 1;
		const char *value = variable_scalar_get(shell.env, "histchars");
		shell.error = 0;
		history_histchars_set(value);
	}

	// Lo que se guarda entre expansiones, al salir
	void history_expansion_free(void) {
		free(g_search_string);
		free(g_search_match);
		free(g_subst_lhs);
		free(g_subst_rhs);
		g_search_string = g_search_match = g_subst_lhs = g_subst_rhs = NULL;
	}

#pragma endregion

#pragma region "Tokenize"

	// Dónde acaba la palabra que empieza en index, como history_tokenize_word: las palabras se
	// separan como las separaría el shell, con sus comillas, $(...) y operadores
	static size_t tokenize_word(const char *string, size_t i) {
		int		delimiter = 0, nest = 0, open = 0;

		if (is_member(string[i], "()\n")) return (i + 1);

		if (isdigit((unsigned char)string[i])) {
			size_t j = i;
			while (isdigit((unsigned char)string[j])) j++;
			if (!string[j]) return (j);
			i = j;
			if (string[j] != '<' && string[j] != '>') goto get_word;
		}

		if (is_member(string[i], "<>;&|")) {
			int peek = string[i + 1];
			if (peek == string[i]) {
				if (peek == '<' && (string[i + 2] == '-' || string[i + 2] == '<')) i++;
				return (i + 2);
			}
			if (peek == '&' && (string[i] == '>' || string[i] == '<')) {
				size_t j = i + 2;
				while (isdigit((unsigned char)string[j])) j++;
				if (string[j] == '-') j++;
				return (j);
			}
			if ((peek == '>' && string[i] == '&') || (peek == '|' && string[i] == '>')) return (i + 2);
			if (peek == '(' && (string[i] == '>' || string[i] == '<')) {
				i += 2;
				open = '(';
				delimiter = ')';
				nest = 1;
				goto get_word;
			}
			return (i + 1);
		}

	get_word:
		if (!delimiter && is_member(string[i], QUOTE_CHARACTERS)) delimiter = string[i++];
		for (; string[i]; i++) {
			if (string[i] == '\\' && string[i + 1] == '\n') {
				i++;
				continue;
			}
			if (string[i] == '\\' && delimiter != '\'' && (delimiter != '"' || is_member(string[i], SLASHIFY_IN_QUOTES))) {
				i++;
				continue;
			}
			if (nest && string[i] == open) {
				nest++;
				continue;
			}
			if (nest && string[i] == delimiter) {
				if (--nest == 0) delimiter = 0;
				continue;
			}
			if (delimiter && string[i] == delimiter) {
				delimiter = 0;
				continue;
			}
			// Sustituciones de órdenes y de procesos, y patrones de extglob
			if (!nest && !delimiter && is_member(string[i], "<>$!@?+*") && string[i + 1] == '(') {
				i += 2;
				open = '(';
				delimiter = ')';
				nest = 1;
				if (!string[i]) break;
				continue;
			}
			if (!delimiter && is_member(string[i], WORD_DELIMITERS)) break;
			if (!delimiter && is_member(string[i], QUOTE_CHARACTERS)) delimiter = string[i];
		}
		return (i);
	}

	static void words_free(char **words) {
		for (int i = 0; words && words[i]; ++i) free(words[i]);
		free(words);
	}

	// Las palabras de una línea, como history_tokenize. Con index, en *found queda la palabra
	// que contiene ese carácter, o -1
	static char **tokenize(const char *string, long index, int *found) {
		char	**words = NULL;
		int		count = 0, size = 0;
		size_t	i = 0;

		if (found) *found = -1;
		while (string[i]) {
			while (string[i] == ' ' || string[i] == '\t' || string[i] == '\n') i++;
			if (!string[i] || (g_comment_char && string[i] == g_comment_char)) break;

			size_t start = i;
			i = tokenize_word(string, start);
			// Un delimitador que no es un blanco forma una palabra con los que le siguen
			if (i == start) {
				i++;
				while (string[i] && is_member(string[i], WORD_DELIMITERS)) i++;
			}
			if (found && index >= (long)start && index < (long)i) *found = count;
			if (count + 2 >= size) {
				size += 10;
				words = realloc(words, size * sizeof(char *));
			}
			words[count++] = ft_strndup(string + start, i - start);
			words[count] = NULL;
		}
		return (words);
	}

	// Las palabras de first a last de la línea, separadas por un espacio, como
	// history_arg_extract: last '$' es la última, y uno negativo cuenta desde el final
	static char *arg_extract(int first, int last, const char *string) {
		char	**words = tokenize(string, -1, NULL);
		int		count = 0;
		char	*result = NULL;

		if (!words) return (NULL);
		while (words[count]) count++;

		if (last < 0)		last = count + last - 1;
		if (first < 0)		first = count + first - 1;
		if (last == '$')	last = count - 1;
		if (first == '$')	first = count - 1;
		last++;

		if (first < count && last <= count && first >= 0 && last >= 0 && first <= last) {
			t_text text = {0};
			for (int i = first; i < last; ++i) {
				text_append(&text, words[i], strlen(words[i]));
				if (i + 1 < last) text_append_char(&text, ' ');
			}
			result = text_take(&text);
			if (!result) result = ft_strdup("");
		}
		words_free(words);
		return (result);
	}

	// La palabra de la línea que contiene el carácter index, como history_find_word
	static char *find_word(const char *line, long index) {
		int		found = -1;
		char	**words = tokenize(line, index, &found);
		char	*word = NULL;

		if (words && found >= 0) word = ft_strdup(words[found]);
		words_free(words);
		return (word);
	}

#pragma endregion

#pragma region "Error"

	// El texto de la expansión que falla, de start a current, con el motivo, como hist_error
	static char *hist_error(const char *string, size_t start, size_t current, int type) {
		const char *messages[] = { "event not found", "bad word specifier", "substitution failed", "unrecognized history modifier", "no previous substitution" };
		t_text text = {0};

		if (string[start] && current > start) text_append(&text, string + start, current - start);
		text_append(&text, ": ", 2);
		text_append(&text, messages[type], strlen(messages[type]));
		return (text_take(&text));
	}

#pragma endregion

#pragma region "Event"

	// La entrada con ese número de evento (history_base + posición), o NULL
	static char *event_line(long which) {
		if (which <= 0 || which > INT_MAX) return (NULL);
		HIST_ENTRY *entry = history_entry_offset((int)which);
		if (!entry) return (NULL);
		return (entry->line);
	}

	// La línea más reciente que empieza por text o, con substring, que lo contiene. En el
	// segundo caso, *index es la última posición del texto en ella, como history_search
	static char *search_line(const char *text, int substring, long *index) {
		size_t len = strlen(text);
		if (!*text) return (NULL);

		for (size_t pos = history_length(); pos > 0; --pos) {
			HIST_ENTRY *entry = history_entry_position(pos - 1);
			if (!entry || !entry->line) continue;
			size_t line_len = strlen(entry->line);
			if (len > line_len) continue;
			if (!substring) {
				if (!strncmp(entry->line, text, len)) return (entry->line);
				continue;
			}
			for (long i = (long)(line_len - len); i >= 0; --i) {
				if (strncmp(entry->line + i, text, len)) continue;
				*index = i;
				return (entry->line);
			}
		}
		return (NULL);
	}

	// El evento que empieza en string[*index] (el carácter de expansión), como get_history_event:
	// !!, !n, !-n, !texto o !?texto?. quote son las comillas que cierran el texto
	static char *find_event(const char *string, size_t *index, int quote) {
		size_t	i = *index;
		long	which = 0;
		int		sign = 1, substring = 0;

		if (string[i] != g_expansion_char) return (NULL);
		i++;

		if (string[i] == g_expansion_char) {
			*index = i + 1;
			return (event_line(history_histcmd() - 1));
		}

		if (string[i] == '-' && isdigit((unsigned char)string[i + 1])) {
			sign = -1;
			i++;
		}
		if (isdigit((unsigned char)string[i])) {
			for (; isdigit((unsigned char)string[i]); i++)
				if (which <= INT_MAX) which = which * 10 + string[i] - '0';
			*index = i;
			if (sign < 0) which = (long)history_histcmd() - which;
			return (event_line(which));
		}

		if (string[i] == '?') {
			substring = 1;
			i++;
		}
		// Solo un ? o el fin de línea cierran el texto de !?; el de !texto, además, los blancos,
		// :, los delimitadores de eventos y de búsqueda y las comillas en las que va
		size_t start = i;
		for (char c; (c = string[i]); i++) {
			if (c == '\n' || (substring && c == '?')) break;
			if (substring) continue;
			if (c == ' ' || c == '\t' || c == ':') break;
			if (i > start && c == '-') break;
			if (c != '-' && is_member(c, EVENT_DELIMITERS)) break;
			if ((g_initialized && is_member(c, SEARCH_DELIMITERS)) || (quote && c == quote)) break;
		}
		char *text = ft_strndup(string + start, i - start);
		if (substring && string[i] == '?') i++;
		*index = i;

		// !? sin texto repite la última búsqueda
		if (!*text && substring) {
			free(text);
			if (!g_search_string) return (NULL);
			text = ft_strdup(g_search_string);
		}

		long	found = 0;
		char	*line = search_line(text, substring, &found);
		if (!line || !substring) {
			free(text);
			return (line);
		}
		free(g_search_string);
		g_search_string = text;
		free(g_search_match);
		g_search_match = find_word(line, found);
		return (line);
	}

#pragma endregion

#pragma region "Word Specifier"

	// El designador de palabras que empieza en spec[*index], como get_history_word_specifier:
	// :n, :n-m, :n-, :n*, ^, $, *, %... NULL si no hay, y &g_bad_word si no existe esa palabra
	static char *word_specifier(const char *spec, const char *from, size_t *index) {
		size_t	i = *index;
		int		first = 0, last = 0, expecting = 0;

		if (spec[i] == ':') {
			i++;
			expecting = 1;
		}

		if (spec[i] == '%') {
			*index = i + 1;
			if (g_search_match) return (ft_strdup(g_search_match));
			return (ft_strdup(""));
		}
		if (spec[i] == '*') {
			*index = i + 1;
			char *result = arg_extract(1, '$', from);
			if (result) return (result);
			return (ft_strdup(""));
		}
		// Sin palabras, NULL: el evento entero
		if (spec[i] == '$') {
			*index = i + 1;
			return (arg_extract('$', '$', from));
		}

		if (spec[i] == '-')	first = 0;
		else if (spec[i] == '^') {
			first = 1;
			i++;
		} else if (isdigit((unsigned char)spec[i]) && expecting) {
			for (first = 0; isdigit((unsigned char)spec[i]); i++)
				if (first < 100000) first = first * 10 + spec[i] - '0';
		} else return (NULL);

		if (spec[i] == '^' || spec[i] == '*') {
			last = '$';
			if (spec[i] == '^') last = 1;
			i++;
		} else if (spec[i] != '-') last = first;
		else {
			i++;
			if (isdigit((unsigned char)spec[i])) {
				for (last = 0; isdigit((unsigned char)spec[i]); i++)
					if (last < 100000) last = last * 10 + spec[i] - '0';
			} else if (spec[i] == '$') {
				i++;
				last = '$';
			} else if (spec[i] == '^') {
				i++;
				last = 1;
			} else last = -1;		// x- es x-$ sin la última palabra
		}

		*index = i;
		char *result = NULL;
		if (last >= first || last == '$' || last < 0) result = arg_extract(first, last, from);
		if (result) return (result);
		return (&g_bad_word);
	}

#pragma endregion

#pragma region "Modifiers"

	// El texto de una sustitución hasta el delimitador, sin la \ que lo protege, como
	// get_subst_pattern. Vacío y sin is_rhs, NULL
	static char *subst_pattern(const char *string, size_t *index, int delimiter, int is_rhs) {
		size_t	i = *index, end = i;
		char	*result = NULL;

		for (; string[end] && string[end] != delimiter; end++)
			if (string[end] == '\\' && string[end + 1] == delimiter) end++;

		if (end > i || is_rhs) {
			t_text text = {0};
			for (size_t k = i; k < end; k++) {
				if (string[k] == '\\' && string[k + 1] == delimiter) k++;
				text_append_char(&text, string[k]);
			}
			result = text_take(&text);
			if (!result) result = ft_strdup("");
		}
		if (string[end]) end++;
		*index = end;
		return (result);
	}

	// Cada & del texto nuevo es el texto buscado; \& es un & sin más, como postproc_subst_rhs
	static void subst_rhs_ampersand(void) {
		t_text text = {0};

		for (size_t i = 0; g_subst_rhs[i]; i++) {
			if (g_subst_rhs[i] == '&') {
				text_append(&text, g_subst_lhs, strlen(g_subst_lhs));
				continue;
			}
			if (g_subst_rhs[i] == '\\' && g_subst_rhs[i + 1] == '&') i++;
			text_append_char(&text, g_subst_rhs[i]);
		}
		free(g_subst_rhs);
		g_subst_rhs = text_take(&text);
		if (!g_subst_rhs) g_subst_rhs = ft_strdup("");
	}

	// Entre comillas simples, como sh_single_quote
	static char *single_quote(const char *string) {
		if (string[0] == '\'' && !string[1]) return (ft_strdup("\\'"));

		t_text text = {0};
		text_append_char(&text, '\'');
		for (const char *c = string; *c; ++c) {
			text_append_char(&text, *c);
			if (*c == '\'') text_append(&text, "\\''", 3);
		}
		text_append_char(&text, '\'');
		return (text_take(&text));
	}

	// Como :q, pero cerrando las comillas en cada blanco, que queda fuera, como quote_breaks
	static char *quote_breaks(const char *string) {
		t_text text = {0};

		text_append_char(&text, '\'');
		for (const char *c = string; *c; ++c) {
			if (*c == '\'')											text_append(&text, "'\\''", 4);
			else if (*c == ' ' || *c == '\t' || *c == '\n') {
				text_append_char(&text, '\'');
				text_append_char(&text, *c);
				text_append_char(&text, '\'');
			} else													text_append_char(&text, *c);
		}
		text_append_char(&text, '\'');
		return (text_take(&text));
	}

	// :s/a/b/ y :& sobre temp: la primera vez que aparece, todas (global) o la primera de cada
	// palabra (by_words). Devuelve 0 si ha cambiado algo
	static int substitute(char **temp, int *global, int by_words) {
		size_t	lhs_len = strlen(g_subst_lhs);
		size_t	rhs_len = strlen(g_subst_rhs);
		size_t	len = strlen(*temp);
		size_t	si = 0, word_end = 0;
		int		failed = 1;

		for (; si + lhs_len <= len; si++) {
			if (by_words && si > word_end) {
				while ((*temp)[si] == ' ' || (*temp)[si] == '\t' || (*temp)[si] == '\n') si++;
				word_end = tokenize_word(*temp, si);
			}
			if (strncmp(*temp + si, g_subst_lhs, lhs_len)) continue;

			t_text text = {0};
			text_append(&text, *temp, si);
			text_append(&text, g_subst_rhs, rhs_len);
			text_append(&text, *temp + si + lhs_len, len - si - lhs_len);
			free(*temp);
			*temp = text_take(&text);
			if (!*temp) *temp = ft_strdup("");
			failed = 0;
			len = strlen(*temp);
			if (*global) {
				si += rhs_len;
				si--;
				(*global)++;
				continue;
			}
			if (by_words) {
				si = word_end;
				continue;
			}
			break;
		}
		return (failed);
	}

	// Los modificadores que siguen al evento y a las palabras (:h, :t, :r, :e, :p, :q, :x, :s,
	// :&, con g, a o G delante). Devuelve -1 con el error en *error, o 1 si hay :p
	static int apply_modifiers(const char *string, size_t *index, char **temp, size_t start, char **error, int *quoting) {
		size_t	i = *index;
		int		print_only = 0;

		while (string[i] == ':') {
			int global = 0, by_words = 0;
			int c = string[i + 1];
			if (c == 'g' || c == 'a') {
				global = 1;
				c = string[++i + 1];
			} else if (c == 'G') {
				by_words = 1;
				c = string[++i + 1];
			}

			if (c == 'q' || c == 'x')	*quoting = c;
			else if (c == 'p')			print_only = 1;
			else if (c == 't') {
				char *slash = strrchr(*temp, '/');
				if (slash) {
					char *tail = ft_strdup(slash + 1);
					free(*temp);
					*temp = tail;
				}
			} else if (c == 'h') {
				char *slash = strrchr(*temp, '/');
				if (slash) *slash = '\0';
			} else if (c == 'r') {
				char *dot = strrchr(*temp, '.');
				if (dot) *dot = '\0';
			} else if (c == 'e') {
				char *dot = strrchr(*temp, '.');
				if (dot) {
					char *suffix = ft_strdup(dot);
					free(*temp);
					*temp = suffix;
				}
			} else if (c == 's' || c == '&') {
				if (c == 's') {
					// Sin delimitador, :s no hace nada
					if (i + 2 >= strlen(string)) {
						i += 2;
						continue;
					}
					int delimiter = (unsigned char)string[i + 2];
					i += 3;
					char *lhs = subst_pattern(string, &i, delimiter, 0);
					// Sin texto buscado, el de antes o el de la última búsqueda con !?
					if (lhs) {
						free(g_subst_lhs);
						g_subst_lhs = lhs;
					} else if (!g_subst_lhs && g_search_string && *g_search_string) g_subst_lhs = ft_strdup(g_search_string);
					free(g_subst_rhs);
					g_subst_rhs = subst_pattern(string, &i, delimiter, 1);
					if (g_subst_lhs && strchr(g_subst_rhs, '&')) subst_rhs_ampersand();
				} else i += 2;

				if (!g_subst_lhs || !*g_subst_lhs) {
					*error = hist_error(string, start, i, NO_PREV_SUBST);
					return (-1);
				}
				if (!g_subst_rhs) g_subst_rhs = ft_strdup("");
				if (strlen(g_subst_lhs) > strlen(*temp)) {
					*error = hist_error(string, start, i, SUBST_FAILED);
					return (-1);
				}
				int failed = substitute(temp, &global, by_words);
				if (global > 1 || !failed) continue;
				*error = hist_error(string, start, i, SUBST_FAILED);
				return (-1);
			} else {
				*error = hist_error(string, i + 1, i + 2, BAD_MODIFIER);
				return (-1);
			}
			i += 2;
		}
		*index = i;
		return (print_only);
	}

#pragma endregion

#pragma region "Expand One"

	// Una expansión que empieza en string[start], como history_expand_internal. current es la
	// línea expandida hasta aquí, para !#. Devuelve -1 con el error en *result, 0 o 1 si hay :p,
	// con el texto en *result y en *end el último carácter que ha usado
	static int expand_one(const char *string, size_t start, int quote, size_t *end, char **result, const char *current) {
		size_t		i = start;
		const char	*event = NULL;

		// Un designador de palabras justo detrás es del evento anterior, como !!
		if (is_member(string[i + 1], ":$*%^")) {
			char	fake[3] = { g_expansion_char, g_expansion_char, '\0' };
			size_t	fake_index = 0;
			i++;
			event = find_event(fake, &fake_index, 0);
		} else if (string[i + 1] == '#') {
			i += 2;
			event = current;
		} else event = find_event(string, &i, quote);

		if (!event) {
			*result = hist_error(string, start, i, EVENT_NOT_FOUND);
			return (-1);
		}

		size_t	word_start = i;
		char	*word = word_specifier(string, event, &i);
		if (word == &g_bad_word) {
			*result = hist_error(string, word_start, i, BAD_WORD_SPEC);
			return (-1);
		}

		char	*temp = word;
		int		quoting = 0;
		if (!temp) temp = ft_strdup(event);
		char	*error = NULL;
		int		print_only = apply_modifiers(string, &i, &temp, i, &error, &quoting);
		if (print_only < 0) {
			free(temp);
			*result = error;
			return (-1);
		}

		if (quoting == 'q' || quoting == 'x') {
			char *quoted = NULL;
			if (quoting == 'q')	quoted = single_quote(temp);
			else				quoted = quote_breaks(temp);
			free(temp);
			temp = quoted;
		}
		*end = i - 1;
		*result = temp;
		return (print_only);
	}

#pragma endregion

#pragma region "Inhibit"

	// Desde start, la siguiente posición del carácter de expansión que no va entre comillas ni
	// protegida, como skip_to_histexp de bash. Las de $(...), <(...) y `...` sí cuentan
	static size_t skip_to_expansion(const char *string, size_t start) {
		size_t	i = start;
		int		pass_next = 0, backq = 0, dquote = 0, old_dquote = 0, comsub = 0;

		while (string[i]) {
			char c = string[i];
			if (pass_next) {
				pass_next = 0;
				i++;
				continue;
			}
			if (c == '\\') {
				pass_next = 1;
				i++;
				continue;
			}
			if (backq && c == '`') {
				backq = 0;
				dquote = old_dquote;
				i++;
				continue;
			}
			if (c == '`') {
				backq = 1;
				old_dquote = dquote;
				dquote = 0;
				i++;
				continue;
			}
			if (dquote && c == g_expansion_char && string[i + 1] == '"') {
				i++;
				continue;
			}
			if (c == g_expansion_char) break;
			if (dquote && c == '\'') {
				i++;
				continue;
			}
			if (c == '\'') {
				i++;
				while (string[i] && string[i] != '\'') i++;
				if (string[i]) i++;
				continue;
			}
			// En modo POSIX, las comillas dobles también protegen
			if (!shell.options.posix && c == '"') {
				dquote = !dquote;
				i++;
				continue;
			}
			if (c == '"') {
				i++;
				while (string[i] && string[i] != '"') {
					if (string[i] == '\\' && string[i + 1]) i++;
					i++;
				}
				if (string[i]) i++;
				continue;
			}
			if ((c == '$' || c == '<' || c == '>') && string[i + 1] == '(' && string[i + 2] != '(') {
				if (!string[i + 2]) return (i + 2);
				i += 2;
				comsub++;
				old_dquote = dquote;
				dquote = 0;
				continue;
			}
			if (comsub && c == ')') {
				comsub--;
				dquote = old_dquote;
				i++;
				continue;
			}
			i++;
		}
		return (i);
	}

	// Los ! que son del shell y no del historial, como bash_history_inhibit_expansion: la
	// negación de [!...], ${!nombre}, $!, el !(...) de extglob, y los que van entre comillas o
	// protegidos. quote es la comilla en la que empieza la línea
	static int inhibit_expansion(const char *string, size_t i, int quote) {
		if (i > 0 && string[i - 1] == '[' && strchr(string + i + 1, ']')) return (1);
		if (i > 1 && string[i - 1] == '{' && string[i - 2] == '$' && strchr(string + i + 1, '}')) return (1);
		if (i > 1 && string[i - 1] == '$' && string[i] == '!') return (1);
		if (shell.options.extglob && i > 1 && string[i + 1] == '(' && strchr(string + i + 2, ')')) return (1);

		size_t si = 0;
		if (quote == '\'') {
			while (string[si] && string[si] != '\'') si++;
			if (!string[si] || si >= i) return (1);
			si++;
		}

		// La primera que no va entre comillas, y las siguientes hasta llegar a i: si i no es una
		// de ellas (va entre comillas o en unas que no se cierran), no se expande
		size_t t = skip_to_expansion(string, si);
		if (t == 0) return (0);
		while (t < i) t = skip_to_expansion(string, t + 1);
		return (t > i);
	}

#pragma endregion

#pragma region "Expand"

	// Hay algo que expandir: un carácter de expansión que no va entre comillas simples, protegido
	// ni inhibido, como el primer recorrido de history_expand
	static int needs_expansion(const char *string, int quote) {
		int		dquote = (quote == '"');
		int		quotes = g_initialized;
		size_t	i = 0;

		if (quote == '\'' && quotes) {
			while (string[i] && string[i] != '\'') i++;
			if (string[i]) i++;
		}
		for (; string[i]; i++) {
			int cc = string[i + 1];
			if (g_comment_char && string[i] == g_comment_char && !dquote && (i == 0 || is_member(string[i - 1], WORD_DELIMITERS))) return (0);
			if (string[i] == g_expansion_char) {
				if (!cc || is_member(cc, NO_EXPAND_CHARS)) continue;
				if (dquote && cc == '"') continue;
				if (inhibit_expansion(string, i, quote)) continue;
				return (1);
			}
			if (dquote && string[i] == '\\' && cc == '"')	i++;
			else if (quotes && string[i] == '"')			dquote = !dquote;
			else if (quotes && !dquote && string[i] == '\'') {
				int dollar = (i > 0 && string[i - 1] == '$');
				i++;
				while (string[i] && string[i] != '\'') {
					if (dollar && string[i] == '\\' && string[i + 1]) i++;
					i++;
				}
				if (!string[i]) break;
			} else if (quotes && string[i] == '\\' && (cc == '\'' || cc == g_expansion_char)) i++;
		}
		return (0);
	}

	// Expande la línea como history_expand de readline. quote es la comilla en la que empieza
	// (' o ", de una línea anterior). Devuelve -1 si falla, con el mensaje en *output; 0 si no
	// cambia; 1 si se ha expandido, y 2 si hay :p y solo hay que mostrarla
	int history_expand_line(const char *line, int quote, char **output) {
		char	*owned = NULL;
		const char *string = line;

		*output = NULL;
		if (!line) return (0);
		if (!g_expansion_char) {
			*output = ft_strdup(line);
			return (0);
		}

		// ^a^b^ es !!:s^a^b^
		if (line[0] == g_subst_char && g_subst_char) {
			t_text text = {0};
			text_append_char(&text, g_expansion_char);
			text_append_char(&text, g_expansion_char);
			text_append(&text, ":s", 2);
			text_append(&text, line, strlen(line));
			string = owned = text_take(&text);
		} else if (!needs_expansion(line, quote)) {
			*output = ft_strdup(line);
			return (0);
		}

		t_text	result = {0};
		size_t	length = strlen(string);
		int		dquote = (quote == '"'), squote = (quote == '\'');
		int		modified = 0, only_printing = 0, pass_next = 0;
		size_t	i = 0;

		// Si la línea empieza dentro de comillas simples, hasta que se cierran no hay nada
		int quotes = g_initialized;
		if (squote && quotes) {
			while (string[i] && string[i] != '\'') text_append_char(&result, string[i++]);
			if (string[i]) text_append_char(&result, string[i++]);
			squote = 0;
		}

		for (; i < length; i++) {
			int c = string[i];
			if (pass_next) {
				pass_next = 0;
				text_append_char(&result, c);
				continue;
			}

			if (c == g_expansion_char) {
				int cc = string[i + 1];
				if (!cc || is_member(cc, NO_EXPAND_CHARS) || (dquote && cc == '"')) {
					text_append_char(&result, c);
					continue;
				}
				// Se decide con lo expandido hasta aquí y la expansión añadida, como en bash
				size_t	saved = result.len;
				text_append_char(&result, c);
				text_append_char(&result, cc);
				int		inhibited = inhibit_expansion(result.value, saved, quote);
				result.len = saved + inhibited;
				result.value[result.len] = '\0';
				if (inhibited) continue;

				int		qc = 0;
				if (dquote) qc = '"';
				if (squote) qc = '\'';
				char	*temp = NULL;
				size_t	end = i;
				int		status = expand_one(string, i, qc, &end, &temp, (result.value) ? result.value : "");
				if (status < 0) {
					text_free(&result);
					free(owned);
					*output = temp;
					return (-1);
				}
				modified = 1;
				if (temp && *temp) text_append(&result, temp, strlen(temp));
				free(temp);
				if (status == 1) only_printing = 1;
				i = end;
				continue;
			}

			if (c == g_comment_char && g_comment_char) {
				if ((!dquote || !quotes) && (i == 0 || is_member(string[i - 1], WORD_DELIMITERS))) {
					text_append(&result, string + i, length - i);
					break;
				}
				text_append_char(&result, c);
				continue;
			}

			if (c == '\\') {
				pass_next = 1;
				text_append_char(&result, c);
			} else if (c == '"') {
				dquote = !dquote;
				text_append_char(&result, c);
			} else if (c == '\'' && squote) {
				squote = 0;
				text_append_char(&result, c);
			} else if (c == '\'' && !dquote && !quotes) {
				squote = 1;
				text_append_char(&result, c);
			} else if (c == '\'' && !dquote) {
				int		dollar = (i > 0 && string[i - 1] == '$');
				size_t	quote_start = i++;
				while (string[i] && string[i] != '\'') {
					if (dollar && string[i] == '\\' && string[i + 1]) i++;
					i++;
				}
				size_t quote_end = i + 1;
				if (quote_end > length) quote_end = length;
				text_append(&result, string + quote_start, quote_end - quote_start);
			} else text_append_char(&result, c);
		}

		free(owned);
		*output = text_take(&result);
		if (!*output) *output = ft_strdup("");
		if (only_printing) return (2);
		return (modified);
	}

#pragma endregion
