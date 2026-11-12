#pragma region "Includes"

	#include "terminal/readinput/completion.h"
	#include "expansion/expansion.h"
	#include "expansion/pattern.h"
	#include "executor/function.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Information"

	// El autocompletado programable, como pcomplete.c de bash: una especificación (t_compspec) dice
	// qué se genera para una palabra, y gen_compspec_completions lo genera en este orden:
	//
	//	1. las acciones (-A y sus letras), cada una con los nombres que empiezan por la palabra
	//	2. -G: las rutas del patrón, sin mirar la palabra
	//	3. -W: la lista expandida y dividida, con las que empiezan por la palabra
	//	4. -F: lo que la función deja en COMPREPLY
	//	5. -C: las líneas que escribe la orden
	//	6. -X quita las que casan con el patrón (con ! delante, las que no), y & es la palabra
	//	7. -P y -S se añaden a cada una
	//	8. sin ninguna, -o dirnames da los directorios; -o plusdirs los añade siempre

#pragma endregion

#pragma region "Names"

	typedef struct s_comp_name {
		const char		*name;
		unsigned int	value;
	} t_comp_name;

	static const t_comp_name g_actions[] = {
		{"alias", CA_ALIAS}, {"arrayvar", CA_ARRAYVAR}, {"binding", CA_BINDING}, {"builtin", CA_BUILTIN},
		{"command", CA_COMMAND}, {"directory", CA_DIRECTORY}, {"disabled", CA_DISABLED}, {"enabled", CA_ENABLED},
		{"export", CA_EXPORT}, {"file", CA_FILE}, {"function", CA_FUNCTION}, {"group", CA_GROUP},
		{"helptopic", CA_HELPTOPIC}, {"hostname", CA_HOSTNAME}, {"job", CA_JOB}, {"keyword", CA_KEYWORD},
		{"running", CA_RUNNING}, {"service", CA_SERVICE}, {"setopt", CA_SETOPT}, {"shopt", CA_SHOPT},
		{"signal", CA_SIGNAL}, {"stopped", CA_STOPPED}, {"user", CA_USER}, {"variable", CA_VARIABLE},
		{NULL, 0}
	};

	static const t_comp_name g_options[] = {
		{"bashdefault", COPT_BASHDEFAULT}, {"default", COPT_DEFAULT}, {"dirnames", COPT_DIRNAMES},
		{"filenames", COPT_FILENAMES}, {"noquote", COPT_NOQUOTE}, {"nosort", COPT_NOSORT},
		{"nospace", COPT_NOSPACE}, {"plusdirs", COPT_PLUSDIRS}, {NULL, 0}
	};

	// Las letras que son acciones: -a es -A alias
	static const struct { char flag; unsigned int action; } g_letters[] = {
		{'a', CA_ALIAS}, {'b', CA_BUILTIN}, {'c', CA_COMMAND}, {'d', CA_DIRECTORY}, {'e', CA_EXPORT},
		{'f', CA_FILE}, {'g', CA_GROUP}, {'j', CA_JOB}, {'k', CA_KEYWORD}, {'s', CA_SERVICE},
		{'u', CA_USER}, {'v', CA_VARIABLE}, {0, 0}
	};

	static int find_name(const t_comp_name *table, const char *name, unsigned int *value) {
		for (size_t i = 0; table[i].name; ++i) {
			if (!strcmp(table[i].name, name)) {
				*value = table[i].value;
				return (0);
			}
		}

		return (1);
	}

	int compspec_action(const char *name, unsigned int *action) {
		return (find_name(g_actions, name, action));
	}

	int compspec_option(const char *name, unsigned int *option) {
		return (find_name(g_options, name, option));
	}

	// Las opciones -o en orden, para escribirlas (complete -p, compopt)
	const char *compspec_option_name(size_t index, unsigned int *option) {
		if (index >= sizeof(g_options) / sizeof(g_options[0]) - 1) return (NULL);

		*option = g_options[index].value;
		return (g_options[index].name);
	}

#pragma endregion

#pragma region "Parse"

	static int replace_text(char **field, const char *value) {
		char *copy = ft_strdup(value);
		if (!copy) return (1);

		free(*field);
		*field = copy;

		return (0);
	}

	// Una opción de compgen o complete. Devuelve 0, o 2 con el error avisado
	int compspec_parse_flag(t_compspec *spec, char flag, const char *value, const char *builtin) {
		for (size_t i = 0; g_letters[i].flag; ++i) {
			if (g_letters[i].flag == flag) {
				spec->actions |= g_letters[i].action;
				return (0);
			}
		}

		unsigned int bit = 0;
		switch (flag) {
			case 'A':
				if (compspec_action(value, &bit)) return (error_print("%s: %s: invalid action name", builtin, value), 2);
				spec->actions |= bit;
				return (0);
			case 'o':
				if (compspec_option(value, &bit)) return (error_print("%s: %s: invalid option name", builtin, value), 2);
				spec->options |= bit;
				return (0);
			case 'G':	return (replace_text(&spec->globpat, value) * 2);
			case 'W':	return (replace_text(&spec->words, value) * 2);
			case 'P':	return (replace_text(&spec->prefix, value) * 2);
			case 'S':	return (replace_text(&spec->suffix, value) * 2);
			case 'F':	return (replace_text(&spec->funcname, value) * 2);
			case 'C':	return (replace_text(&spec->command, value) * 2);
			case 'X':	return (replace_text(&spec->filterpat, value) * 2);
		}

		return (0);
	}

	void compspec_free(t_compspec *spec) {
		if (!spec) return;

		free(spec->globpat);
		free(spec->words);
		free(spec->prefix);
		free(spec->suffix);
		free(spec->funcname);
		free(spec->command);
		free(spec->filterpat);
		memset(spec, 0, sizeof(t_compspec));
	}

#pragma endregion

#pragma region "Generate"

	#pragma region "Words"

		// Corta la lista de -W en palabras por los caracteres de IFS sin comillas, como
		// split_at_delims de bash: las comillas, la barra y $( ), ${ } y ` ` protegen lo que tienen
		// dentro
		static size_t word_end(const char *text, size_t start, const char *delimiters) {
			size_t	i = start;
			int		depth = 0;
			char	quote = 0;

			for (; text[i]; ++i) {
				char c = text[i];

				if (quote) {
					if (c == '\\' && quote != '\'' && text[i + 1]) ++i;
					else if (c == quote) quote = 0;
					continue;
				}
				if (c == '\\' && text[i + 1])				{ ++i; continue; }
				if (c == '\'' || c == '"' || c == '`')	{ quote = c; continue; }
				if (c == '$' && (text[i + 1] == '(' || text[i + 1] == '{')) { depth++; ++i; continue; }
				if (depth && (c == ')' || c == '}'))		{ depth--; continue; }
				if (!depth && strchr(delimiters, c))		break;
			}

			return (i);
		}

		// Las palabras de -W expandidas como bash (sin rutas) que empiezan por la palabra
		static void add_wordlist(t_matches *matches, const char *list, const char *word) {
			const char	*delimiters = variable_scalar_get(shell.env, "IFS");
			size_t		i = 0;

			shell.error = 0;
			if (!delimiters) delimiters = " \t\n";
			while (list[i]) {
				while (list[i] && strchr(delimiters, list[i])) ++i;
				if (!list[i]) break;

				size_t end = word_end(list, i, delimiters);
				t_field *fields = expand_text_split(list + i, end - i);
				for (t_field *field = fields; field; field = field->next) {
					if (!strncmp(field->value, word, strlen(word))) matches_append(matches, field->value, 0);
				}
				field_free(fields);
				i = end;
			}
		}

	#pragma endregion

	#pragma region "Function"

		// -F: la función recibe la orden, la palabra y la anterior, y deja las opciones en
		// COMPREPLY, que después se borra, como en bash
		static void add_function(t_matches *matches, const char *name, const t_comp_line *line) {
			if (line->builtin) error_print("%s: warning: -F option may not work as you expect", line->builtin);

			t_function *function = function_find(name);
			if (!function) {
				error_print("completion: function `%s' not found", name);
				return;
			}

			char *argv[] = {(char *)name, (char *)line->command, (char *)line->word, (char *)line->previous, NULL};
			function_call(function, 4, argv);

			t_var *reply = variable_get(shell.env, "COMPREPLY", 1);
			shell.error = 0;
			if (reply && (reply->flags & (VAR_ARRAY | VAR_ASSOCIATIVE))) {
				t_var **elements = NULL;
				int count = variable_elements(reply, &elements);
				for (int i = 0; i < count; ++i) {
					if (elements[i]->data.scalar) matches_append(matches, elements[i]->data.scalar, 0);
				}
				free(elements);
			}
			else if (reply && reply->data.scalar) matches_append(matches, reply->data.scalar, 0);
			variable_unset(shell.env, "COMPREPLY", 0);
		}

	#pragma endregion

	#pragma region "Command"

		// Un argumento entre comillas simples para el texto de la orden
		static void append_quoted(t_text *out, const char *value) {
			text_append_char(out, ' ');
			text_append_char(out, '\'');
			for (; value && *value; ++value) {
				if (*value == '\'')	text_append(out, "'\\''", 4);
				else				text_append_char(out, *value);
			}
			text_append_char(out, '\'');
		}

		// -C: la orden se ejecuta con la orden, la palabra y la anterior como argumentos, y cada
		// línea que escribe es una opción
		static void add_command(t_matches *matches, const char *command, const t_comp_line *line) {
			if (line->builtin) error_print("%s: warning: -C option may not work as you expect", line->builtin);

			t_text text = {0};
			text_append(&text, "$(", 2);
			text_append(&text, command, strlen(command));
			append_quoted(&text, line->command);
			append_quoted(&text, line->word);
			append_quoted(&text, line->previous);
			text_append_char(&text, ')');
			size_t	len = text.len;
			char	*source = text_take(&text);
			if (!source) return;

			// El texto vive mientras se ejecuta la orden en un hijo
			t_cleanup cleanup;
			cleanup_push(&cleanup, release_string, &source);
			char *output = expand_text(source, len, SEGMENT_DOUBLE, 0);
			cleanup_pop(&cleanup);
			free(source);
			if (!output) return;

			char *start = output;
			while (*start) {
				char *newline = strchr(start, '\n');
				if (newline) *newline = '\0';
				matches_append(matches, start, 0);
				if (!newline) break;
				start = newline + 1;
			}
			free(output);
		}

	#pragma endregion

	#pragma region "Filter"

		// -X: el patrón, con & cambiado por la palabra (\& es un & literal)
		static char *filter_pattern(const char *filter, const char *word) {
			t_text out = {0};

			for (size_t i = 0; filter[i]; ++i) {
				if (filter[i] == '\\' && filter[i + 1] == '&') {
					text_append(&out, "\\&", 2);
					++i;
				}
				else if (filter[i] == '&')	text_append(&out, word, strlen(word));
				else						text_append_char(&out, filter[i]);
			}

			return (text_take(&out));
		}

		// Quita las que casan con el patrón, o con ! delante las que no casan
		static void apply_filter(t_matches *matches, const char *filter, const char *word) {
			int negate = (filter[0] == '!');
			char *pattern = filter_pattern(filter + negate, word);
			if (!pattern) return;

			int flags = PATTERN_DEFAULT;
			if (shell.options.extglob) flags |= PATTERN_EXTGLOB;

			size_t kept = 0;
			for (size_t i = 0; i < matches->count; ++i) {
				int match = pattern_match(pattern, matches->items[i].name, flags);
				if (match != negate) {
					free(matches->items[i].name);
					continue;
				}
				matches->items[kept++] = matches->items[i];
			}
			matches->count = kept;
			free(pattern);
		}

	#pragma endregion

	#pragma region "Affixes"

		static void apply_affixes(t_matches *matches, const char *prefix, const char *suffix) {
			if (!prefix && !suffix) return;

			for (size_t i = 0; i < matches->count; ++i) {
				char *joined = ft_strjoin_sep((prefix) ? prefix : "", matches->items[i].name, (suffix) ? suffix : "", J_FREE_NONE);
				if (!joined) continue;
				free(matches->items[i].name);
				matches->items[i].name = joined;
			}
		}

	#pragma endregion

	#pragma region "Generate"

		static void release_matches(void *data) {
			matches_free(data);
		}

		// Las opciones de la especificación para la palabra, en el orden de bash. Devuelve un
		// array terminado en NULL, o NULL si no hay ninguna. La lista va a la pila de limpieza:
		// -W, -F y -C pueden crear hijos que terminan mientras se genera
		char **compspec_generate(const t_compspec *spec, const t_comp_line *line, size_t *count) {
			t_matches	matches = {0};
			const char	*word = (line->word) ? line->word : "";
			t_cleanup	cleanup;

			*count = 0;
			cleanup_push(&cleanup, release_matches, &matches);
			for (unsigned int bit = 1; bit <= CA_DIRECTORY; bit <<= 1) {
				if (spec->actions & bit) matches_action(&matches, (t_comp_action)bit, word);
			}

			if (spec->globpat) {
				int		paths_count = 0;
				char	**paths = glob_paths(spec->globpat, &paths_count);
				for (int i = 0; i < paths_count; ++i) matches_append(&matches, paths[i], 0);
				array_free(paths);
			}
			if (spec->words)	add_wordlist(&matches, spec->words, word);
			if (spec->funcname)	add_function(&matches, spec->funcname, line);
			if (spec->command)	add_command(&matches, spec->command, line);
			if (spec->filterpat) apply_filter(&matches, spec->filterpat, word);
			apply_affixes(&matches, spec->prefix, spec->suffix);

			if (!matches.count && (spec->options & COPT_DIRNAMES))	matches_paths(&matches, word, 1);
			if (spec->options & COPT_PLUSDIRS)						matches_paths(&matches, word, 1);
			cleanup_pop(&cleanup);

			if (!matches.count) return (matches_free(&matches), NULL);

			char **names = malloc((matches.count + 1) * sizeof(char *));
			if (!names) return (matches_free(&matches), NULL);
			for (size_t i = 0; i < matches.count; ++i) names[i] = matches.items[i].name;
			names[matches.count] = NULL;
			*count = matches.count;
			free(matches.items);

			return (names);
		}

	#pragma endregion

#pragma endregion
