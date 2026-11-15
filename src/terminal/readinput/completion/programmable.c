#pragma region "Includes"

	#include "terminal/readinput/completion.h"
	#include "expansion/expansion.h"
	#include "expansion/pattern.h"
	#include "executor/function.h"
	#include "executor/xtrace.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <stdio.h>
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

#pragma region "Table"

	// Las especificaciones de complete, por nombre de orden. -D, -E e -I usan los nombres de bash,
	// y se listan como bash: su tabla tiene 512 cubos que se recorren en orden, con el último en
	// llegar primero en cada uno. Una especificación que se cambia conserva su sitio
	typedef struct s_comp_entry {
		char				*name;
		t_compspec			spec;
		unsigned int		arrival;
		struct s_comp_entry	*next;
	} t_comp_entry;

	static t_comp_entry		*g_table;
	static unsigned int		g_arrivals;
	static unsigned int		*g_current_options;		// las de la orden que se completa, para compopt
	static int				g_function_status;		// lo que devolvió la función de -F: 124 pide repetir

	#pragma region "Copy"

		static char *copy_field(const char *value, int *failed) {
			if (!value) return (NULL);

			char *copy = ft_strdup(value);
			if (!copy) *failed = 1;
			return (copy);
		}

		int compspec_copy(t_compspec *target, const t_compspec *source) {
			int failed = 0;

			target->actions = source->actions;
			target->options = source->options;
			target->globpat = copy_field(source->globpat, &failed);
			target->words = copy_field(source->words, &failed);
			target->prefix = copy_field(source->prefix, &failed);
			target->suffix = copy_field(source->suffix, &failed);
			target->funcname = copy_field(source->funcname, &failed);
			target->command = copy_field(source->command, &failed);
			target->filterpat = copy_field(source->filterpat, &failed);
			if (failed) compspec_free(target);

			return (failed);
		}

	#pragma endregion

	#pragma region "Find"

		static t_comp_entry *entry_find(const char *name) {
			for (t_comp_entry *entry = g_table; entry; entry = entry->next) {
				if (!strcmp(entry->name, name)) return (entry);
			}

			return (NULL);
		}

		t_compspec *compspec_find(const char *name) {
			t_comp_entry *entry = entry_find(name);

			return ((entry) ? &entry->spec : NULL);
		}

	#pragma endregion

	#pragma region "Set"

		int compspec_set(const char *name, const t_compspec *spec) {
			t_compspec copy;
			if (compspec_copy(&copy, spec)) return (1);

			t_comp_entry *entry = entry_find(name);
			if (entry) {
				compspec_free(&entry->spec);
				entry->spec = copy;
				return (0);
			}

			entry = calloc(1, sizeof(t_comp_entry));
			if (entry) entry->name = ft_strdup(name);
			if (!entry || !entry->name) {
				free(entry);
				compspec_free(&copy);
				return (1);
			}
			entry->spec = copy;
			entry->arrival = ++g_arrivals;
			entry->next = g_table;
			g_table = entry;

			return (0);
		}

	#pragma endregion

	#pragma region "Remove"

		static void entry_free(t_comp_entry *entry) {
			compspec_free(&entry->spec);
			free(entry->name);
			free(entry);
		}

		int compspec_remove(const char *name) {
			for (t_comp_entry **link = &g_table; *link; link = &(*link)->next) {
				if (strcmp((*link)->name, name)) continue;

				t_comp_entry *entry = *link;
				*link = entry->next;
				entry_free(entry);
				return (0);
			}

			return (1);
		}

		void compspec_clear(void) {
			while (g_table) {
				t_comp_entry *entry = g_table;
				g_table = entry->next;
				entry_free(entry);
			}
		}

	#pragma endregion

	#pragma region "List"

		// FNV-1 de 32 bits, el hash de bash
		static unsigned int bash_hash(const char *key) {
			unsigned int hash = 2166136261u;

			for (size_t i = 0; key[i]; ++i) {
				hash *= 16777619u;
				hash ^= (unsigned char)key[i];
			}

			return (hash);
		}

		static int compare_entries(const void *a, const void *b) {
			const t_comp_entry	*first = *(t_comp_entry *const *)a, *second = *(t_comp_entry *const *)b;
			unsigned int		first_bucket = bash_hash(first->name) & 511, second_bucket = bash_hash(second->name) & 511;

			if (first_bucket != second_bucket) return ((first_bucket > second_bucket) - (first_bucket < second_bucket));
			return ((first->arrival < second->arrival) - (first->arrival > second->arrival));
		}

		// Los nombres en el orden en que bash los lista. Devuelve un array que hay que liberar (no
		// los nombres), o NULL si no hay ninguno
		const char **compspec_names(size_t *count) {
			*count = 0;
			for (t_comp_entry *entry = g_table; entry; entry = entry->next) (*count)++;
			if (!*count) return (NULL);

			t_comp_entry	**entries = malloc(*count * sizeof(t_comp_entry *));
			const char		**names = malloc((*count + 1) * sizeof(char *));
			if (!entries || !names) {
				free(entries);
				free(names);
				*count = 0;
				return (NULL);
			}

			size_t i = 0;
			for (t_comp_entry *entry = g_table; entry; entry = entry->next) entries[i++] = entry;
			qsort(entries, *count, sizeof(t_comp_entry *), compare_entries);
			for (i = 0; i < *count; ++i) names[i] = entries[i]->name;
			names[*count] = NULL;
			free(entries);

			return (names);
		}

	#pragma endregion

	#pragma region "Current"

		// Las opciones de la especificación que se está usando, mientras corre su función (compopt
		// sin nombre las cambia). NULL fuera de una
		unsigned int *compspec_current_options(void) {
			return (g_current_options);
		}

		void compspec_set_current_options(unsigned int *options) {
			g_current_options = options;
		}

		// La función de -F devolvió 124: ha cambiado las especificaciones y hay que volver a buscar
		int compspec_retry(void) {
			return (g_function_status == 124);
		}

	#pragma endregion

#pragma endregion

#pragma region "Print"

	static void append_single(t_text *out, const char *text) {
		text_append_char(out, '\'');
		for (; *text; ++text) {
			if (*text == '\'')	text_append(out, "'\\''", 4);
			else				text_append_char(out, *text);
		}
		text_append_char(out, '\'');
	}

	static void append_argument(t_text *out, const char *option, const char *value, int quoted) {
		if (!value) return;

		text_append_char(out, ' ');
		text_append(out, option, strlen(option));
		text_append_char(out, ' ');
		if (quoted)	append_single(out, value);
		else		text_append(out, value, strlen(value));
	}

	// El nombre como lo escribe bash: -D, -E e -I para los especiales, y entre comillas si hace falta
	static void append_name(t_text *out, const char *name) {
		text_append_char(out, ' ');
		if (!strcmp(name, COMPSPEC_DEFAULT))		text_append(out, "-D", 2);
		else if (!strcmp(name, COMPSPEC_EMPTY))		text_append(out, "-E", 2);
		else if (!strcmp(name, COMPSPEC_INITIAL))	text_append(out, "-I", 2);
		else										xtrace_append_word(out, name);
	}

	// La línea de complete -p, como print_one_completion de bash
	char *compspec_print(const char *name, const t_compspec *spec) {
		static const t_comp_name letters[] = {
			{"-a", CA_ALIAS}, {"-b", CA_BUILTIN}, {"-c", CA_COMMAND}, {"-d", CA_DIRECTORY}, {"-e", CA_EXPORT},
			{"-f", CA_FILE}, {"-g", CA_GROUP}, {"-j", CA_JOB}, {"-k", CA_KEYWORD}, {"-s", CA_SERVICE},
			{"-u", CA_USER}, {"-v", CA_VARIABLE}, {NULL, 0}
		};
		static const t_comp_name named[] = {
			{"arrayvar", CA_ARRAYVAR}, {"binding", CA_BINDING}, {"disabled", CA_DISABLED}, {"enabled", CA_ENABLED},
			{"function", CA_FUNCTION}, {"helptopic", CA_HELPTOPIC}, {"hostname", CA_HOSTNAME}, {"running", CA_RUNNING},
			{"setopt", CA_SETOPT}, {"shopt", CA_SHOPT}, {"signal", CA_SIGNAL}, {"stopped", CA_STOPPED}, {NULL, 0}
		};
		t_text out = {0};

		text_append(&out, "complete", 8);
		for (size_t i = 0; g_options[i].name; ++i) {
			if (spec->options & g_options[i].value) append_argument(&out, "-o", g_options[i].name, 0);
		}
		for (size_t i = 0; letters[i].name; ++i) {
			if (!(spec->actions & letters[i].value)) continue;
			text_append_char(&out, ' ');
			text_append(&out, letters[i].name, 2);
		}
		for (size_t i = 0; named[i].name; ++i) {
			if (spec->actions & named[i].value) append_argument(&out, "-A", named[i].name, 0);
		}
		append_argument(&out, "-G", spec->globpat, 1);
		append_argument(&out, "-W", spec->words, 1);
		append_argument(&out, "-P", spec->prefix, 1);
		append_argument(&out, "-S", spec->suffix, 1);
		append_argument(&out, "-X", spec->filterpat, 1);
		append_argument(&out, "-C", spec->command, 1);
		append_argument(&out, "-F", spec->funcname, 0);
		append_name(&out, name);
		text_append_char(&out, '\n');

		return (text_take(&out));
	}

	// La línea de compopt: todas las opciones, con -o las puestas y +o las demás
	char *compspec_print_options(const char *name, unsigned int options) {
		t_text out = {0};

		text_append(&out, "compopt", 7);
		for (size_t i = 0; g_options[i].name; ++i) {
			text_append(&out, (options & g_options[i].value) ? " -o " : " +o ", 4);
			text_append(&out, g_options[i].name, strlen(g_options[i].name));
		}
		if (name) append_name(&out, name);
		text_append_char(&out, '\n');

		return (text_take(&out));
	}

#pragma endregion

#pragma region "Line"

	// La línea que se completa partida como command_line_to_word_list de bash: la orden en la que
	// está el cursor (desde el último ; & | ( o salto de línea), en palabras separadas por blancos,
	// y los caracteres de COMP_WORDBREAKS que no son blancos ni comillas forman palabras propias
	// (a=b da a, = y b). Las comillas se conservan

	#define COMP_WORDBREAKS_DEFAULT	" \t\n\"'><=;|&(:"

	// COMP_WORDBREAKS, o sin ella la de bash, con @ si hostcomplete está activa
	const char *completion_word_breaks(void) {
		const char *breaks = variable_scalar_get(shell.env, "COMP_WORDBREAKS");
		shell.error = 0;
		if (breaks) return (breaks);
		return ((shell.options.hostcomplete) ? "@" COMP_WORDBREAKS_DEFAULT : COMP_WORDBREAKS_DEFAULT);
	}

	static int is_separator(char c) {
		return (c == ';' || c == '&' || c == '|' || c == '(' || c == ')' || c == '\n');
	}

	// Avanza por un carácter con las comillas abiertas
	static size_t skip_quoted(const char *line, size_t i, char *quote) {
		char c = line[i];

		if (*quote == '\'') {
			if (c == '\'') *quote = 0;
			return (i + 1);
		}
		if (c == '\\' && line[i + 1]) return (i + 2);
		if (*quote == '"') {
			if (c == '"') *quote = 0;
			return (i + 1);
		}
		if (c == '\'' || c == '"') *quote = c;

		return (i + 1);
	}

	// Dónde empieza y acaba la orden del cursor
	static void command_bounds(const char *line, size_t cursor, size_t *start, size_t *end) {
		char	quote = 0;
		size_t	i = 0;

		*start = 0;
		while (i < cursor) {
			if (!quote && is_separator(line[i])) *start = i + 1;
			i = skip_quoted(line, i, &quote);
		}
		while (*start < cursor && strchr(" \t", line[*start])) (*start)++;
		*end = strlen(line);
		while (line[i]) {
			if (!quote && is_separator(line[i])) {
				*end = i;
				break;
			}
			i = skip_quoted(line, i, &quote);
		}
		if (*end < cursor) *end = cursor;
	}

	static int add_word(t_comp_words *words, const char *line, size_t from, size_t to) {
		char **grown = realloc(words->words, (words->count + 2) * sizeof(char *));
		if (!grown) return (1);

		words->words = grown;
		words->words[words->count] = ft_strndup(line + from, to - from);
		if (!words->words[words->count]) return (1);
		words->words[++words->count] = NULL;

		return (0);
	}

	// Parte la orden del cursor. Si el cursor está entre blancos, su palabra es una vacía nueva
	int compline_split(const char *line, size_t cursor, t_comp_words *words) {
		const char *breaks = completion_word_breaks();

		memset(words, 0, sizeof(t_comp_words));
		words->cword = -1;
		command_bounds(line, cursor, &words->start, &words->end);

		size_t i = words->start;
		while (i < words->end) {
			while (i < words->end && strchr(" \t\n", line[i])) i++;
			if (i >= words->end) break;

			size_t from = i;
			if (strchr(breaks, line[i]) && line[i] != '"' && line[i] != '\'') {
				while (i < words->end && strchr(breaks, line[i]) && !strchr(" \t\n\"'", line[i])) i++;
			}
			else {
				char quote = 0;
				while (i < words->end && (quote || !strchr(breaks, line[i]) || line[i] == '"' || line[i] == '\'')) {
					i = skip_quoted(line, i, &quote);
				}
				if (i > words->end) i = words->end;
			}

			// El cursor entre blancos, antes de esta palabra: va una vacía
			if (words->cword < 0 && cursor < from) {
				words->cword = words->count;
				words->word_start = cursor;
				if (add_word(words, line, cursor, cursor)) return (compline_free(words), 1);
			}
			if (words->cword < 0 && cursor >= from && cursor <= i) {
				words->cword = words->count;
				words->word_start = from;
			}
			if (add_word(words, line, from, i)) return (compline_free(words), 1);
		}
		if (words->cword < 0) {
			words->cword = words->count;
			words->word_start = cursor;
			if (add_word(words, line, cursor, cursor)) return (compline_free(words), 1);
		}

		return (0);
	}

	void compline_free(t_comp_words *words) {
		array_free(words->words);
		memset(words, 0, sizeof(t_comp_words));
	}

	// Una palabra sin comillas ni barras, como la que recibe la función de -F
	char *compline_dequote(const char *text, size_t len) {
		t_text	out = {0};
		char	quote = 0;

		for (size_t i = 0; i < len; ++i) {
			char c = text[i];

			if (quote == '\'') {
				if (c == '\'')	quote = 0;
				else			text_append_char(&out, c);
				continue;
			}
			if (c == '\\' && i + 1 < len && (!quote || strchr("\"\\$`", text[i + 1]))) {
				text_append_char(&out, text[++i]);
				continue;
			}
			if (c == '"')						quote = (quote) ? 0 : '"';
			else if (c == '\'' && !quote)		quote = '\'';
			else								text_append_char(&out, c);
		}

		return (text_take(&out));
	}

#pragma endregion

#pragma region "Variables"

	static void set_number(const char *name, long value) {
		char number[32];

		snprintf(number, sizeof(number), "%ld", value);
		variable_scalar_set(shell.env, name, number, 0, VAR_NONE, 0);
	}

	// COMP_LINE, COMP_POINT, COMP_TYPE, COMP_KEY, COMP_WORDS y COMP_CWORD para -F y -C, como
	// bind_compfunc_variables de bash
	void compline_bind(const char *line, size_t cursor, const t_comp_words *words, int type) {
		char *command = ft_strndup(line + words->start, words->end - words->start);
		if (command) variable_scalar_set(shell.env, "COMP_LINE", command, 0, VAR_NONE, 0);
		free(command);
		set_number("COMP_POINT", (long)(cursor - words->start));
		set_number("COMP_TYPE", type);
		set_number("COMP_KEY", '\t');

		variable_unset(shell.env, "COMP_WORDS", 0);
		for (int i = 0; i < words->count; ++i) variable_array_set(shell.env, "COMP_WORDS", i, words->words[i], 0, 0);
		set_number("COMP_CWORD", words->cword);
		shell.error = 0;
	}

	void compline_unbind(void) {
		static const char *names[] = {"COMP_LINE", "COMP_POINT", "COMP_TYPE", "COMP_KEY", "COMP_WORDS", "COMP_CWORD", NULL};

		for (size_t i = 0; names[i]; ++i) variable_unset(shell.env, names[i], 0);
		shell.error = 0;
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
			g_function_status = function_call(function, 4, argv);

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
			g_function_status = 0;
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
