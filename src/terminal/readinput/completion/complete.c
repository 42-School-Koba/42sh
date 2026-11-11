#pragma region "Includes"

	#include "expansion/pattern.h"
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
	#define SPECIAL_CHARS	" \t\n\\\"'<>=;|&()#$`?*[]!{}"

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

		// Los nombres de variables y de usuarios no se escapan
		static int quoted_kind(t_complete_kind kind) {
			return (kind != COMPLETE_VARIABLE && kind != COMPLETE_BRACE && kind != COMPLETE_USER);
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

			for (size_t i = 0; i < len; ++i) {
				char c = name[i];

				if (quote == QUOTE_SINGLE && c == '\'') {
					text_append(out, "'\\''", 4);
					continue;
				}
				if (quote == QUOTE_DOUBLE && strchr("\"\\$`", c)) text_append_char(out, '\\');
				if (quote == QUOTE_NONE && (strchr(SPECIAL_CHARS, c) || (c == '~' && !i && completion->word_start))) text_append_char(out, '\\');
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

			if (!quoted_kind(completion->kind)) {
				text_append(&out, name, len);
				if (unique && completion->kind == COMPLETE_BRACE)	text_append_char(&out, '}');
				if (unique && completion->kind == COMPLETE_USER)	text_append_char(&out, '/');
				if (unique && completion->kind == COMPLETE_VARIABLE && completion->end_quote == QUOTE_NONE) text_append_char(&out, ' ');
				return (text_take(&out));
			}

			t_quote quote = append_quoted(&out, completion, name, len);
			if (unique && directory) text_append_char(&out, '/');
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

#pragma region "AutoComplete"							("Tab")

	void autocomplete(void) {
		t_completion	completion;
		t_matches		matches;

		if (!buffer.value) return;
		int repeated = repeated_tab();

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
		matches_collect(&completion, &matches);

		if (!matches.count) {
			display_beep();
			forget_tab();
		}
		else if (matches.count == 1) {
			const t_match *match = &matches.items[0];
			insert_match(&completion, match->name, strlen(match->name), 1, match->directory);
			forget_tab();
		}
		else {
			size_t common = common_prefix(&matches);
			if (common > strlen(completion.prefix))	insert_match(&completion, matches.items[0].name, common, 0, 0);
			else if (repeated)						show_matches(&matches);
			else									display_beep();
			remember_tab();
		}

		matches_free(&matches);
		completion_free(&completion);
	}

#pragma endregion
