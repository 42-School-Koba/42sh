#pragma region "Includes"

	#include "expansion/expansion.h"
	#include "expansion/pattern.h"
	#include "internal/alias.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "terminal/terminal.h"
	#include "terminal/readinput/completion.h"
	#include "terminal/readinput/display.h"
	#include "terminal/readinput/keys.h"
	#include "terminal/readinput/readinput.h"
	#include "utils/utils.h"

	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>
	#include <sys/stat.h>

#pragma endregion

// Tab, como en readline: con una sola opción se completa entera; con varias se escribe lo que
// tienen en común, y si eso no añade nada, suena el aviso. El segundo Tab seguido las lista.

#pragma region "Variables"

	// Fuera de comillas se escapan con \, como hace bash al completar ficheros
	// Como bash_quote_filename de bash: un nombre se escapa solo si tiene alguno de QUOTE_TRIGGER;
	// entonces llevan \ los de QUOTE_ESCAPED (y # al principio), los de COMP_WORDBREAKS y un ~
	// al principio si el fichero existe
	#define QUOTE_TRIGGER	" \t\n\\\"'@<>=;|&()#$`?*[!:{~"
	#define QUOTE_ESCAPED	" \t\n!\"$&'()*,;<>?[\\]^`{|}"

	// Cuántas opciones se listan sin preguntar antes, como completion-query-items
	#define QUERY_ITEMS		100

	// El buffer tras el último Tab que no ha completado del todo
	static char		*g_tab_line;
	static size_t	g_tab_position;

#pragma endregion

#pragma region "Repeated Tab"

	static void forget_tab(void) {
		free(g_tab_line);
		g_tab_line = NULL;
	}

	// Cualquier otra tecla entre dos Tab hace que el segundo no liste, como en readline
	void autocomplete_forget(void) {
		forget_tab();
	}

	static void remember_tab(void) {
		forget_tab();
		g_tab_line = ft_strdup(buffer.value);
		g_tab_position = buffer.position;
	}

	// La tecla anterior fue un Tab que no completó del todo, y el buffer está igual
	static int repeated_tab(void) {
		return (g_tab_line && g_tab_position == buffer.position && !strcmp(g_tab_line, buffer.value));
	}

#pragma endregion

#pragma region "Replacement"

	#pragma region "Quoted Kind"

		// Los nombres de variables, de usuarios y de máquinas no se escapan
		static int quoted_kind(t_complete_kind kind) {
			return (kind != COMPLETE_VARIABLE && kind != COMPLETE_BRACE && kind != COMPLETE_USER && kind != COMPLETE_HOSTNAME);
		}

	#pragma endregion

	#pragma region "Quote Char"

		static char quote_char(t_quote quote) {
			if (quote == QUOTE_SINGLE) return ('\'');
			return ('"');
		}

	#pragma endregion

	#pragma region "Name"

		// El nombre escrito para la comilla abierta: con \ fuera de comillas, escapando " \ $ `
		// entre comillas dobles y cerrando y abriendo para un ' entre comillas simples. Si la
		// comilla se abrió dentro de lo que se sustituye, se vuelve a abrir. Devuelve la comilla abierta al final
		static t_quote append_quoted(t_text *out, const t_completion *completion, const char *name, size_t len) {
			t_quote quote = completion->start_quote;

			if (quote == QUOTE_NONE && completion->end_quote != QUOTE_NONE) {
				quote = completion->end_quote;
				text_append_char(out, quote_char(quote));
			}

			int			escape = 0;
			const char	*breaks = completion_word_breaks();
			for (size_t i = 0; i < len && !escape; ++i) escape = (strchr(QUOTE_TRIGGER, name[i]) != NULL);
			char		*whole = (escape && len && name[0] == '~') ? ft_strndup(name, len) : NULL;
			struct stat	info;
			int			tilde = (whole && completion->word_start && !stat(whole, &info));
			free(whole);

			for (size_t i = 0; i < len; ++i) {
				char c = name[i];

				if (quote == QUOTE_SINGLE && c == '\'') {
					text_append(out, "'\\''", 4);
					continue;
				}
				if (quote == QUOTE_DOUBLE && strchr("\"\\$`", c)) text_append_char(out, '\\');
				if (quote == QUOTE_NONE && escape && (strchr(QUOTE_ESCAPED, c) || strchr(breaks, c) || (c == '#' && !i) || (c == '~' && !i && tilde))) text_append_char(out, '\\');
				text_append_char(out, c);
			}
			return (quote);
		}

	#pragma endregion

	#pragma region "Replacement"

		// Lo que sustituye al texto desde start hasta el cursor. Una opción única lleva detrás
		// un espacio, o / si es un directorio, y cierra la comilla que haya abierta
		static char *replacement(const t_completion *completion, const char *name, size_t len, int unique, int directory) {
			t_text out = {0};

			// Autocompletado programable sin -o filenames: tal cual, con un espacio salvo -o nospace
			if (completion->raw) {
				text_append(&out, name, len);
				if (unique && !completion->nospace) text_append_char(&out, ' ');
				return (text_take(&out));
			}

			if (!quoted_kind(completion->kind)) {
				text_append(&out, name, len);
				if (unique && completion->kind == COMPLETE_BRACE)	text_append_char(&out, '}');
				if (unique && completion->kind == COMPLETE_USER)	text_append_char(&out, '/');
				if (unique && completion->kind == COMPLETE_VARIABLE && completion->end_quote == QUOTE_NONE) text_append_char(&out, ' ');
				if (unique && completion->kind == COMPLETE_HOSTNAME)	text_append_char(&out, ' ');
				return (text_take(&out));
			}

			// Con direxpand, el directorio expandido va delante y se escapa con el nombre, como un todo
			t_quote quote = QUOTE_NONE;
			if (completion->rewrite) {
				t_text full = {0};
				text_append(&full, completion->rewrite, strlen(completion->rewrite));
				text_append(&full, name, len);
				quote = append_quoted(&out, completion, (full.value) ? full.value : "", full.len);
				text_free(&full);
			}
			else quote = append_quoted(&out, completion, name, len);
			if (unique && directory) text_append_char(&out, '/');
			else if (unique && completion->nospace) {
				if (quote != QUOTE_NONE) text_append_char(&out, quote_char(quote));
			}
			else if (unique) {
				if (quote != QUOTE_NONE) text_append_char(&out, quote_char(quote));
				text_append_char(&out, ' ');
			}
			return (text_take(&out));
		}

	#pragma endregion

	#pragma region "Insert"

		// Sustituye el buffer desde start hasta el cursor, como un solo paso de deshacer. Si ya
		// hay un espacio detrás del cursor, no se añade otro, como en readline
		static void replace_text(size_t start, const char *text) {
			size_t len = strlen(text);
			if (len && text[len - 1] == ' ' && buffer.position < buffer.length && buffer.value[buffer.position] == ' ') len--;
			size_t removed = buffer.position - start;
			size_t new_length = buffer.length - removed + len;

			undo_push(0);
			while (new_length + 1 >= buffer.size) {
				char *grown = realloc(buffer.value, buffer.size * 2);
				if (!grown) return;
				buffer.value = grown;
				buffer.size *= 2;
			}

			memmove(&buffer.value[start + len], &buffer.value[buffer.position], buffer.length - buffer.position);
			memcpy(&buffer.value[start], text, len);
			buffer.length = new_length;
			buffer.position = start + len;
			buffer.value[buffer.length] = '\0';
		}

		static void insert_match(const t_completion *completion, const char *name, size_t len, int unique, int directory) {
			char *text = replacement(completion, name, len, unique, directory);
			if (!text) return;
			replace_text(completion->start, text);
			free(text);
		}

	#pragma endregion

#pragma endregion

#pragma region "Common Prefix"

	// Bytes que comparten todas las opciones, sin cortar un carácter UTF-8
	static size_t common_prefix(const t_matches *matches) {
		const char	*first = matches->items[0].name;
		size_t		len = strlen(first);

		for (size_t i = 1; i < matches->count; ++i) {
			const char *name = matches->items[i].name;
			size_t same = 0;
			while (same < len && name[same] == first[same]) same++;
			len = same;
		}
		while (len && (first[len] & 0xC0) == 0x80) len--;
		return (len);
	}

#pragma endregion

#pragma region "List"

	#pragma region "Width"

		// Columnas que ocupa el texto en el terminal
		static size_t text_width(const char *text) {
			size_t width = 0;
			size_t len = strlen(text);

			while (len) {
				size_t bytes;
				width += display_char_width(text, len, &bytes);
				text += bytes;
				len -= bytes;
			}
			return (width);
		}

		// Los directorios se listan con / detrás
		static size_t match_width(const t_match *match) {
			return (text_width(match->name) + (match->directory != 0));
		}

	#pragma endregion

	#pragma region "Format"

		// Las opciones en columnas, de arriba abajo y de izquierda a derecha, como readline:
		// cada columna mide lo que la más ancha más 2
		static char *format_matches(const t_matches *matches) {
			t_text	out = {0};
			size_t	widest = 0;

			for (size_t i = 0; i < matches->count; ++i)
				if (match_width(&matches->items[i]) > widest) widest = match_width(&matches->items[i]);

			size_t column_width = widest + 2;
			size_t columns = terminal.cols / column_width;
			if (!columns) columns = 1;
			size_t rows = (matches->count + columns - 1) / columns;

			for (size_t row = 0; row < rows; ++row) {
				for (size_t column = 0; column < columns; ++column) {
					size_t index = row + column * rows;
					if (index >= matches->count) break;

					const t_match *match = &matches->items[index];
					text_append(&out, match->name, strlen(match->name));
					if (match->directory) text_append_char(&out, '/');

					// La última de la fila no se rellena
					if (index + rows < matches->count && column + 1 < columns)
						for (size_t pad = match_width(match); pad < column_width; ++pad) text_append_char(&out, ' ');
				}
				text_append(&out, "\r\n", 2);
			}
			return (text_take(&out));
		}

	#pragma endregion

	#pragma region "Ask"

		// Con muchas opciones se pregunta antes de listarlas. y, Y o espacio dicen que sí
		static int ask_display(size_t count) {
			char question[96];

			snprintf(question, sizeof(question), "Display all %zu possibilities? (y or n)", count);
			display_write(question, strlen(question));

			while (1) {
				t_key			key;
				t_key_status	status = key_read(&key, 0);

				free(key.paste);
				if (status == KEY_RESIZE)		terminal.pending_resize = 1;
				if (status == KEY_CHILD)		terminal.pending_child = 1;
				if (status == KEY_INTERRUPT)	terminal.pending_interrupt = 1;
				if (status != KEY_OK) return (0);
				if (key.len != 1) continue;

				// Ctrl+C no solo dice que no: como en bash, corta también la línea
				unsigned char c = key.bytes[0];
				if (c == 3)								terminal.pending_interrupt = 1;
				if (c == 'y' || c == 'Y' || c == ' ')	return (1);
				if (c == 'n' || c == 'N' || c == 127 || c == 3 || c == 7 || c == 27) return (0);
				display_beep();
				display_write("", 0);
			}
		}

	#pragma endregion

	#pragma region "Show"

		// Lista las opciones debajo de la línea y vuelve a empezarla debajo del listado
		static void show_matches(const t_matches *matches) {
			display_finish("");

			int show = 1;
			if (matches->count > QUERY_ITEMS) {
				show = ask_display(matches->count);
				display_write("\r\n", 2);
			}
			if (show) {
				char *list = format_matches(matches);
				if (list) display_write(list, strlen(list));
				free(list);
			}
			display_restart();
		}

	#pragma endregion

#pragma endregion

#pragma region "Glob"

	#pragma region "Matches"

		// Las rutas que coinciden con el patrón. Como en bash, también en cd: no se filtran
		static void glob_matches(const t_completion *completion, t_matches *matches) {
			int		count = 0;
			char	**paths = glob_paths(completion->glob, &count);

			memset(matches, 0, sizeof(*matches));
			if (!paths) return;
			matches->items = calloc(count, sizeof(t_match));
			if (!matches->items) count = 0;

			for (int i = 0; i < count; ++i) {
				struct stat	info;
				int			directory = (stat(paths[i], &info) == 0 && S_ISDIR(info.st_mode));

				size_t len = strlen(paths[i]);
				if (directory && len > 1 && paths[i][len - 1] == '/') paths[i][len - 1] = '\0';
				matches->items[matches->count].name = paths[i];
				matches->items[matches->count].directory = directory;
				matches->count++;
			}
			// Sin memoria para la lista, las rutas no se usan
			for (int i = count; paths[i]; ++i) free(paths[i]);
			free(paths);
		}

	#pragma endregion

	#pragma region "Complete"

		// Una palabra con comodines, como bash: con una sola ruta, la palabra entera pasa a ser
		// esa ruta; con varias no cambia nada y el segundo Tab las lista
		static void glob_complete(const t_completion *completion, int repeated) {
			t_matches matches;

			glob_matches(completion, &matches);
			if (matches.count == 1) {
				t_completion	whole = *completion;
				const t_match	*match = &matches.items[0];

				whole.kind = COMPLETE_FILE;
				whole.start_quote = QUOTE_NONE;
				whole.end_quote = QUOTE_NONE;
				whole.word_start = 1;
				char *text = replacement(&whole, match->name, strlen(match->name), 1, match->directory);
				if (text) replace_text(completion->glob_start, text);
				free(text);
				forget_tab();
			}
			else if (matches.count && repeated) {
				show_matches(&matches);
				remember_tab();
			}
			else {
				display_beep();
				if (matches.count)	remember_tab();
				else				forget_tab();
			}
			matches_free(&matches);
		}

	#pragma endregion

#pragma endregion

#pragma region "Programmable"

	static void finish_completion(const t_completion *completion, t_matches *matches, int repeated);

	#pragma region "Find"

		// La especificación de la palabra del cursor, como programmable_completions de bash: en
		// la primera palabra, -E si la línea entera está vacía o -I (también si la palabra está
		// vacía, tras ; o ( o espacios); en las demás, la de la orden, la de su nombre sin
		// directorio o -D. Sin ninguna, el autocompletado de siempre
		static const t_compspec *find_compspec(const t_comp_words *words, char **command) {
			*command = NULL;
			if (!shell.options.progcomp) return (NULL);
			if (!words->cword) {
				if (!buffer.length && compspec_find(COMPSPEC_EMPTY)) return (compspec_find(COMPSPEC_EMPTY));
				return (compspec_find(COMPSPEC_INITIAL));
			}

			*command = compline_dequote(words->words[0], strlen(words->words[0]));
			if (!*command) return (NULL);

			const t_compspec *spec = compspec_find(*command);
			const char *slash = strrchr(*command, '/');
			if (!spec && slash) spec = compspec_find(slash + 1);
			if (!spec) spec = compspec_find(COMPSPEC_DEFAULT);

			return (spec);
		}

		// progcomp_alias, como bash: si la orden no tiene especificación (ni -D), la orden es un
		// alias y la línea se rehace con su valor en su sitio, con la especificación de la primera
		// palabra del valor, también a través de otros alias. words y el cursor pasan a ser los
		// de la línea nueva, que se deja en *line. Un alias cuyo valor empieza por su propio nombre
		// termina la búsqueda (bash da vueltas hasta 32 y avisa en mitad de la línea)
		static const t_compspec *alias_compspec(t_comp_words *words, char **command, char **line, size_t *cursor) {
			if (!shell.options.progcomp || !shell.options.progcomp_alias || !words->cword || !*command) return (NULL);

			for (int count = 0; count < 32; ++count) {
				const char *value = alias_get_value(*command);
				if (!value || !*value) return (NULL);
				size_t length = strcspn(value, "()<>;&| \t\n");
				if (!length || (strlen(*command) == length && !strncmp(value, *command, length))) return (NULL);

				const char	*source = (*line) ? *line : buffer.value;
				size_t		at = words->start;
				while (source[at] == ' ' || source[at] == '\t' || source[at] == '\n') at++;
				size_t		old_length = strlen(words->words[0]);
				char		*joined = ft_strjoin_sep(ft_strndup(source, at), value, source + at + old_length, J_FREE_VAL_1);
				if (!joined) return (NULL);
				if (*cursor >= at + old_length)	*cursor = *cursor + strlen(value) - old_length;
				free(*line);
				*line = joined;

				compline_free(words);
				free(*command);
				*command = NULL;
				if (compline_split(*line, *cursor, words)) return (NULL);
				const t_compspec *spec = find_compspec(words, command);
				if (spec) return (spec);
			}
			return (NULL);
		}

	#pragma endregion

	#pragma region "Matches"

		// Las opciones generadas como lista del Tab. Con -o filenames se marcan los directorios;
		// sin -o nosort se ordenan y se quitan las repetidas, como readline
		static void to_matches(char **names, size_t count, unsigned int options, t_matches *matches) {
			memset(matches, 0, sizeof(*matches));
			for (size_t i = 0; i < count; ++i) {
				struct stat	info;
				int			directory = ((options & COPT_FILENAMES) && !stat(names[i], &info) && S_ISDIR(info.st_mode));
				matches_append(matches, names[i], directory);
			}
			if (!(options & COPT_NOSORT)) matches_sort(matches);
		}

	#pragma endregion

	#pragma region "Release"

		// La función de -F y las órdenes de -W y -C pueden crear hijos que terminan mientras se
		// genera: lo que vive en el heap va a la pila de limpieza
		static void release_spec(void *data) {
			compspec_free(data);
		}

		static void release_words(void *data) {
			compline_free(data);
		}

		// La línea que se edita y su prompt: un hijo que termina mientras se completa los libera
		static void release_line(void *data) {
			(void)data;
			free(buffer.value);
			buffer.value = NULL;
			free(term_prompt);
			term_prompt = NULL;
		}

	#pragma endregion

	#pragma region "Generate"

		// Genera las opciones de la especificación con COMP_* puestas, como gen_compspec_completions
		// de bash. Devuelve las opciones -o, que la función puede cambiar con compopt
		static unsigned int generate(const t_compspec *found, const t_comp_words *words, const char *line_text, size_t cursor, const char *command, const char *word, int repeated, t_matches *matches) {
			t_compspec spec;
			memset(matches, 0, sizeof(*matches));
			if (compspec_copy(&spec, found)) return (0);

			// La función puede cambiar la tabla: se usa una copia
			unsigned int	options = spec.options;
			const char		*previous = (words->cword > 0) ? words->words[words->cword - 1] : "";
			t_comp_line		line = {command, word, previous, NULL};
			size_t			count = 0;

			t_cleanup cleanup;
			cleanup_push(&cleanup, release_spec, &spec);
			compline_bind(line_text, cursor, words, (repeated) ? '?' : '\t');
			compspec_set_current_options(&options);
			char **names = compspec_generate(&spec, &line, &count);
			compspec_set_current_options(NULL);
			compline_unbind();
			cleanup_pop(&cleanup);

			// Sin ninguna, -o default completa ficheros
			if (!count && (options & COPT_DEFAULT)) {
				t_compspec fallback = {0};
				fallback.actions = CA_FILE;
				names = compspec_generate(&fallback, &line, &count);
				options |= COPT_FILENAMES;
			}
			to_matches(names, count, options, matches);
			array_free(names);
			if (options & COPT_FILENAMES) matches_fignore(matches);
			compspec_free(&spec);

			return (options);
		}

	#pragma endregion

	#pragma region "Complete"

		// El Tab con una especificación de complete. Devuelve 0 si no hay ninguna que aplicar, o si
		// no sale nada y -o bashdefault pide el autocompletado de siempre
		static int programmable_complete(int repeated) {
			t_comp_words words;
			if (compline_split(buffer.value, buffer.position, &words)) return (0);

			// La palabra del cursor y su sitio son los de la línea que se edita, también si la
			// especificación sale de un alias
			size_t	word_start = words.word_start;
			char				*command = NULL;
			char				*line = NULL;
			size_t				cursor = buffer.position;
			const t_compspec	*found = find_compspec(&words, &command);
			if (!found) found = alias_compspec(&words, &command, &line, &cursor);
			if (!found) {
				free(command);
				free(line);
				compline_free(&words);
				return (0);
			}

			// La palabra es el texto tal cual sin la comilla de apertura, como el de readline
			size_t	text_start = word_start;
			if (buffer.value[text_start] == '\'' || buffer.value[text_start] == '"') text_start++;
			if (text_start > buffer.position) text_start = buffer.position;
			char		*text = ft_strndup(buffer.value + text_start, buffer.position - text_start);
			char		*word = compline_dequote(buffer.value + word_start, buffer.position - word_start);
			t_matches	matches;
			t_cleanup	line_cleanup, words_cleanup, command_cleanup, text_cleanup, word_cleanup, alias_cleanup;
			cleanup_push(&line_cleanup, release_line, NULL);
			cleanup_push(&alias_cleanup, release_string, &line);
			cleanup_push(&words_cleanup, release_words, &words);
			cleanup_push(&command_cleanup, release_string, &command);
			cleanup_push(&text_cleanup, release_string, &text);
			cleanup_push(&word_cleanup, release_string, &word);
			// Una función que devuelve 124 ha cargado otra especificación: se busca y se genera de
			// nuevo, como en bash, hasta 32 veces
			const char		*line_text = (line) ? line : buffer.value;
			unsigned int	options = generate(found, &words, line_text, cursor, (command) ? command : "", (text) ? text : "", repeated, &matches);
			for (int retries = 0; compspec_retry() && retries < 32; ++retries) {
				free(command);
				command = NULL;
				matches_free(&matches);
				if (!(found = find_compspec(&words, &command))) break;
				options = generate(found, &words, line_text, cursor, (command) ? command : "", (text) ? text : "", repeated, &matches);
			}
			cleanup_pop(&word_cleanup);
			cleanup_pop(&text_cleanup);
			cleanup_pop(&command_cleanup);
			cleanup_pop(&words_cleanup);
			cleanup_pop(&alias_cleanup);
			cleanup_pop(&line_cleanup);
			free(command);
			free(line);
			free(text);
			compline_free(&words);

			if (!matches.count && (options & COPT_BASHDEFAULT)) {
				free(word);
				return (0);
			}

			t_completion completion = {0};
			completion.kind = COMPLETE_FILE;
			completion.start = word_start;
			completion.prefix = word;
			completion.word_start = 1;
			completion.raw = !(options & COPT_FILENAMES) || (options & COPT_NOQUOTE);
			completion.nospace = ((options & COPT_NOSPACE) != 0);
			if (buffer.value[word_start] == '\'' || buffer.value[word_start] == '"') {
				completion.start_quote = (buffer.value[word_start] == '\'') ? QUOTE_SINGLE : QUOTE_DOUBLE;
				completion.start = word_start + 1;
			}

			finish_completion(&completion, &matches, repeated);
			matches_free(&matches);
			completion_free(&completion);

			return (1);
		}

	#pragma endregion

#pragma endregion

#pragma region "AutoComplete"							("Tab")

	// Con las opciones ya generadas: una se pone entera; con varias, lo que tienen en común, y
	// si eso no añade nada, el segundo Tab las lista
	static void finish_completion(const t_completion *completion, t_matches *matches, int repeated) {
		if (!matches->count) {
			display_beep();
			forget_tab();
		}
		else if (matches->count == 1) {
			const t_match *match = &matches->items[0];
			insert_match(completion, match->name, strlen(match->name), 1, match->directory);
			forget_tab();
		}
		else {
			size_t common = common_prefix(matches);
			if (common > strlen(completion->prefix))	insert_match(completion, matches->items[0].name, common, 0, 0);
			else if (repeated)							show_matches(matches);
			else										display_beep();
			remember_tab();
		}
	}

	// Lo que readline completa como nombres de ficheros, a los que se aplica FIGNORE
	static int filename_kind(t_complete_kind kind) {
		return (kind == COMPLETE_FILE || kind == COMPLETE_EXECUTABLE || kind == COMPLETE_DIRECTORY || kind == COMPLETE_COMMAND || kind == COMPLETE_USER);
	}

	void autocomplete(void) {
		t_completion	completion;
		t_matches		matches;

		if (!buffer.value) return;
		int repeated = repeated_tab();

		if (programmable_complete(repeated)) return;

		if (!completion_context(buffer.value, buffer.position, &completion)) {
			display_beep();
			forget_tab();
			return;
		}
		if (completion.glob) {
			glob_complete(&completion, repeated);
			completion_free(&completion);
			return;
		}
		// Si llega una tecla mientras se buscan, nada: la tecla se atiende al momento
		if (!matches_collect_interruptible(&completion, &matches)) {
			forget_tab();
			completion_free(&completion);
			return;
		}
		if (filename_kind(completion.kind)) matches_fignore(&matches);
		finish_completion(&completion, &matches, repeated);
		matches_free(&matches);
		completion_free(&completion);
	}

#pragma endregion
