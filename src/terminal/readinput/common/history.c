#pragma region "Includes"

	#include "terminal/readinput/history.h"
	#include "expansion/pattern.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <stdint.h>

#pragma endregion

#pragma region "Variables"

	#define HIST_MAXSIZE 50000							// Hard maximum history entries

	static char			hist_control[4096];				// History control settings used to exclude when adding to history
	static char			hist_ignore[4096];				// Command patterns used to exclude when adding to history
	static char			hist_timeformat[4096];			// Timestamp format used when displaying history entries
	static char			hist_file[4096];				// Path to the history file
	static size_t		hist_filesize		= INT_MAX;	// Máximo de órdenes en el fichero: sin HISTFILESIZE, sin límite
	static size_t		hist_size			= INT_MAX;	// Máximo de órdenes en memoria: sin HISTSIZE, sin límite

	static size_t		capacity			= 10;		// Size of the history array
	static size_t		length				= 0;		// Length of the history array
	static size_t		position			= 0;		// Current position in the history
	static size_t		event				= 1;		// Current event number

	static size_t		first_cmd			= 1;		// First command number used when displaying history entries
	static int			rewritten			= 0;		// history -c o -d: sin histappend, al salir el fichero queda como la lista

	static uint64_t		*seen				= NULL;		// Huellas de las entradas que tenía el fichero la última vez
	static size_t		seen_count			= 0;
	static char			seen_file[4096];				// El fichero de esas huellas
	
	static int			pushed				= 0;		// history -s ya ha cambiado la última entrada, como hist_last_line_pushed de bash
	static int			added				= 0;		// Tracks whether the last added command is still considered active; cleared when ignored, removed, or after navigation
	static int			begining			= 0;		// Flag set when the history position is at the first entry (can't move up)
	static int			middle				= 0;		// Flag set when navigating within the history (not at begining or end)

	static HIST_ENTRY	**history			= NULL;		// History array

#pragma endregion

#pragma region "Size"

	#pragma region "Get"

		// Get the maximum size for the history
		size_t history_size_get(int type) {
			if (type == HIST_MEM)	return (hist_size);
			if (type == HIST_FILE)	return (hist_filesize);

			return (hist_size);
		}

	#pragma endregion

	#pragma region "Set"

		// Set a maximum size for the history
		void history_size_set(size_t value, int type) {
			if (type == HIST_FILE) hist_filesize = ft_min(value, HIST_MAXSIZE);
			if (type == HIST_MEM) {
				hist_size  = ft_min(value, HIST_MAXSIZE);
				if (hist_size < length) {
					capacity = (hist_size < 10) ? 10 : hist_size;

					HIST_ENTRY **tmp_history = calloc(capacity + 1, sizeof(HIST_ENTRY *));
					size_t i = 0;

					for (size_t start = length - hist_size; start < length; ++start) {
						tmp_history[i++] = history[start];
						history[start] = NULL;
					}
					tmp_history[i] = NULL;

					size_t first = first_cmd + (length - hist_size);
					history_clear();

					first_cmd = first;
					length = hist_size;
					position = (length > 0) ? length - 1 : 0;
					history = tmp_history;
				}
			}
		}

	#pragma endregion

	#pragma region "Unset"

		// Remove the size limitation for the history
		void history_size_unset(int type) {
			if (type == HIST_MEM)	hist_size = INT_MAX;
			if (type == HIST_FILE)	hist_filesize = INT_MAX;
		}

	#pragma endregion

	#pragma region "Re-Size"

		// Initialize or resize the history
		// - If `initialize` is 1 or `history` is NULL, it sets up a new buffer with a default capacity
		// - If the buffer is full, it doubles the capacity by a power of 2 and preserves existing entries
		static void history_resize(int initialize) {
			if (initialize || !history) {
				if (history) history_clear();
				capacity = 10;
				first_cmd = 1;
				position = length = 0;

				HIST_ENTRY **new_history = realloc(history, (capacity + 1) * sizeof(HIST_ENTRY *));
				if (new_history) {
					history = new_history;
					*history = NULL;
				}
			} else if (length == capacity) {
				capacity *= 2;

				HIST_ENTRY **new_history = realloc(history, (capacity + 1) * sizeof(HIST_ENTRY *));
				if (new_history) history = new_history;
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "Local"

	#pragma region "Set File"

		void history_file_set(const char *filename) {
			if (!filename || !*filename) {
				hist_file[0] = '\0';
				return;
			}

			strncpy(hist_file, filename, 4095);
			hist_file[4095] = '\0';
		}

	#pragma endregion

	#pragma region "Seen"

		// Huella de una entrada: su texto y su marca de tiempo
		static uint64_t entry_hash(const HIST_ENTRY *entry) {
			uint64_t hash = 14695981039346656037ULL ^ (uint64_t)entry->timestamp;

			for (const unsigned char *c = (const unsigned char *)entry->line; *c; ++c) {
				hash ^= *c;
				hash *= 1099511628211ULL;
			}

			return (hash);
		}

		static int compare_hash(const void *a, const void *b) {
			uint64_t first = *(const uint64_t *)a, second = *(const uint64_t *)b;

			return ((first > second) - (first < second));
		}

		// Las huellas ordenadas de unas entradas, de un array de punteros o de una lista
		static uint64_t *hashes_of(HIST_ENTRY *const *entries, const HIST_ENTRY *list, size_t count) {
			uint64_t *hashes = (count) ? malloc(count * sizeof(uint64_t)) : NULL;
			if (!hashes) return (NULL);

			for (size_t i = 0; i < count; ++i) hashes[i] = entry_hash((entries) ? entries[i] : &list[i]);
			qsort(hashes, count, sizeof(uint64_t), compare_hash);

			return (hashes);
		}

		// Recuerda las entradas que tiene el fichero tras leerlo o escribirlo: history -n trae solo
		// las que no estaban, las que otras sesiones han escrito después. Se queda las huellas
		static void seen_install(const char *path, uint64_t *hashes, size_t count) {
			free(seen);
			seen = hashes;
			seen_count = (hashes) ? count : 0;
			strncpy(seen_file, path, sizeof(seen_file) - 1);
			seen_file[sizeof(seen_file) - 1] = '\0';
		}

		static void seen_set(const char *path, HIST_ENTRY *const *entries, const HIST_ENTRY *list, size_t count) {
			seen_install(path, hashes_of(entries, list, count), count);
		}

		static int in_list(const uint64_t *hashes, size_t count, const HIST_ENTRY *entry) {
			uint64_t hash = entry_hash(entry);

			return (hashes && count && bsearch(&hash, hashes, count, sizeof(uint64_t), compare_hash) != NULL);
		}

		static int seen_has(const HIST_ENTRY *entry) {
			return (in_list(seen, seen_count, entry));
		}

	#pragma endregion

	#pragma region "Append Entry"

		// Quita la entrada más antigua, que deja sitio cuando el historial está lleno
		static void drop_oldest() {
			if (!history || !length) return;

			free(history[0]->line);
			free(history[0]);
			length--;
			memmove(&history[0], &history[1], length * sizeof(HIST_ENTRY *));
			history[length] = NULL;
			first_cmd++;
		}

		// Añade al final una entrada leída de un fichero, que ya está guardada, y se queda su línea
		static int append_entry(HIST_ENTRY *source) {
			history_resize(0);
			if (!history) return (1);
			if (length >= hist_size) drop_oldest();

			HIST_ENTRY *entry = malloc(sizeof(HIST_ENTRY));
			if (!entry) return (1);
			*entry = *source;
			entry->saved = 1;
			source->line = NULL;

			history[length++] = entry;
			history[length] = NULL;

			return (0);
		}

		// Añade las entradas como bash: si son más de las que caben, las primeras salen enseguida,
		// así que no se copian, pero cuentan para la numeración
		static void append_list(t_hist_list *list, int only_new) {
			size_t skip = 0;

			if (!hist_size) return;
			if (!only_new && list->count > hist_size) skip = list->count - hist_size;
			first_cmd += skip;

			for (size_t i = skip; i < list->count; ++i) {
				if (only_new && seen_has(&list->entries[i])) continue;
				if (append_entry(&list->entries[i])) break;
			}

			history_set_pos_last();
			added = 0;
			begining = middle = 0;
		}

	#pragma endregion

	#pragma region "Read"

		// history -r: las entradas del fichero se añaden al final, como en bash
		int history_read(const char *filename) {
			if (!filename) filename = hist_file;

			shell.error = 0;
			if (!*filename) return (1);

			t_hist_list list = {NULL, 0, 0};
			if (hist_file_load(filename, &list)) return (hist_list_free(&list), 1);

			if (!strcmp(filename, hist_file)) seen_set(filename, NULL, list.entries, list.count);
			append_list(&list, 0);
			hist_list_free(&list);

			return (0);
		}

	#pragma endregion

	#pragma region "Read New"

		// history -n: las entradas que el fichero no tenía la última vez que se leyó o se escribió,
		// que son las que han guardado otras sesiones desde entonces
		int history_read_append(const char *filename) {
			if (!filename) filename = hist_file;

			shell.error = 0;
			if (!*filename) return (1);

			t_hist_list list = {NULL, 0, 0};
			if (hist_file_load(filename, &list)) return (hist_list_free(&list), 1);

			// Con otro fichero, lo que ya se tiene en memoria
			if (strcmp(filename, seen_file)) {
				HIST_ENTRY **entries = (length) ? malloc(length * sizeof(HIST_ENTRY *)) : NULL;
				for (size_t i = 0; entries && i < length; ++i) entries[i] = history[i];
				seen_set(filename, entries, NULL, (entries) ? length : 0);
				free(entries);
			}

			// Las huellas antes de añadir, que se queda las líneas
			uint64_t *hashes = hashes_of(NULL, list.entries, list.count);
			append_list(&list, 1);
			if (!strcmp(filename, hist_file))	seen_install(filename, hashes, list.count);
			else								free(hashes);
			hist_list_free(&list);

			return (0);
		}

	#pragma endregion

	#pragma region "Merge"

		typedef struct s_ranked {
			HIST_ENTRY	*entry;
			size_t		position;
		}	t_ranked;

		// Agrupa las líneas iguales, la más reciente primero
		static int compare_ranked(const void *a, const void *b) {
			const t_ranked *first = a, *second = b;

			int order = strcmp(first->entry->line, second->entry->line);
			if (order) return (order);

			return ((first->position < second->position) - (first->position > second->position));
		}

		// erasedups entre sesiones: de cada línea se queda la última
		static size_t erase_merged_dups(HIST_ENTRY **merged, size_t count) {
			t_ranked *ranked = malloc(count * sizeof(t_ranked));
			if (!ranked) return (count);

			for (size_t i = 0; i < count; ++i) ranked[i] = (t_ranked){merged[i], i};
			qsort(ranked, count, sizeof(t_ranked), compare_ranked);
			for (size_t i = 1; i < count; ++i) {
				if (!strcmp(ranked[i].entry->line, ranked[i - 1].entry->line)) merged[ranked[i].position] = NULL;
			}
			free(ranked);

			size_t kept = 0;
			for (size_t i = 0; i < count; ++i) {
				if (merged[i]) merged[kept++] = merged[i];
			}

			return (kept);
		}

		// Las entradas del fichero y las de la sesión que aún no están en él, en orden de marca de
		// tiempo. Con el mismo segundo van antes las del fichero
		static HIST_ENTRY **merge_entries(t_hist_list *file, size_t *count, int other_file) {
			size_t unsaved = 0;
			for (size_t i = 0; i < length; ++i) unsaved += !history[i]->saved;

			// En otro fichero que HISTFILE no se marca lo guardado, así que lo que ya tiene no se
			// repite. En HISTFILE no se mira: una orden repetida en el mismo segundo se perdería
			uint64_t *in_file = (other_file && file->count) ? malloc(file->count * sizeof(uint64_t)) : NULL;
			for (size_t i = 0; in_file && i < file->count; ++i) in_file[i] = entry_hash(&file->entries[i]);
			if (in_file) qsort(in_file, file->count, sizeof(uint64_t), compare_hash);

			HIST_ENTRY **merged = malloc((file->count + unsaved + 1) * sizeof(HIST_ENTRY *));
			if (!merged) return (free(in_file), NULL);

			size_t from_file = 0, from_memory = 0, total = 0;
			while (1) {
				while (from_memory < length && (history[from_memory]->saved || in_list(in_file, file->count, history[from_memory]))) from_memory++;
				int file_left = (from_file < file->count), memory_left = (from_memory < length);
				if (!file_left && !memory_left) break;

				if (file_left && (!memory_left || file->entries[from_file].timestamp <= history[from_memory]->timestamp))
					merged[total++] = &file->entries[from_file++];
				else
					merged[total++] = history[from_memory++];
			}

			free(in_file);
			*count = total;
			return (merged);
		}

	#pragma endregion

	#pragma region "Write"

		// Opciones de HISTCONTROL
		static int hist_control_has(const char *option) {
			char control[sizeof(hist_control)];
			strcpy(control, hist_control);

			for (char *token = ft_strtok(control, ":", 30); token; token = ft_strtok(NULL, ":", 30)) {
				if (!strcmp(token, option)) return (1);
			}

			return (0);
		}

		// Después de escribir, todo lo de la sesión está en el fichero
		static void mark_saved() {
			for (size_t i = 0; i < length; ++i) history[i]->saved = 1;
		}

		// history -w y la salida después de history -c o -d sin histappend: el fichero queda con
		// lo que hay en memoria, recortado a HISTFILESIZE
		static int write_memory(const char *filename) {
			t_hist_lock lock;
			if (hist_file_lock(filename, &lock, NULL)) return (1);

			size_t start = (length > hist_filesize) ? length - hist_filesize : 0;
			int failed = hist_file_store(&lock, (history) ? history + start : NULL, length - start);
			hist_file_unlock(&lock);
			if (failed) return (1);

			if (!strcmp(filename, hist_file)) {
				mark_saved();
				seen_set(filename, (history) ? history + start : NULL, NULL, length - start);
				rewritten = 0;
			}

			return (0);
		}

		// history -a y la salida: lo que el fichero tenga ahora, de esta y de otras sesiones, más lo
		// nuevo de esta, ordenado por marca de tiempo y recortado a HISTFILESIZE por lo más antiguo.
		// Así ninguna sesión pierde lo que otra ha guardado entretanto
		static int write_merged(const char *filename) {
			t_hist_lock lock;
			t_hist_list file = {NULL, 0, 0};
			if (hist_file_lock(filename, &lock, &file)) return (hist_list_free(&file), 1);

			size_t count = 0;
			HIST_ENTRY **merged = merge_entries(&file, &count, strcmp(filename, hist_file) != 0);
			if (!merged) return (hist_file_unlock(&lock), hist_list_free(&file), 1);

			size_t total = count;
			if (hist_control_has("erasedups")) count = erase_merged_dups(merged, count);
			size_t start = (count > hist_filesize) ? count - hist_filesize : 0;

			// Si no cambia nada, el fichero se deja como está
			int failed = 0;
			if (total != file.count || start || count != total) failed = hist_file_store(&lock, merged + start, count - start);
			hist_file_unlock(&lock);

			if (!failed && !strcmp(filename, hist_file)) {
				mark_saved();
				seen_set(filename, merged + start, NULL, count - start);
			}
			free(merged);
			hist_list_free(&file);

			return (failed);
		}

		// Guarda el historial: append 1 es history -a, 0 history -w y -1 la salida del shell
		int history_write(const char *filename, int append) {
			if (!filename) filename = hist_file;

			shell.error = 0;
			if (!*filename) return (1);

			// Al salir se mezcla, salvo que la lista se haya editado (history -c o -d) sin histappend:
			// entonces el fichero queda como la lista, como en bash
			if (append == -1) append = !(rewritten && !shell.options.histappend);

			if (append) return (write_merged(filename));
			return (write_memory(filename));
		}

	#pragma endregion

	#pragma region "Free"

		void history_file_clear() {
			free(seen);
			seen = NULL;
			seen_count = 0;
			seen_file[0] = '\0';
		}

	#pragma endregion

#pragma endregion

#pragma region "Add"

	#pragma region "Set Hist Control"

	// Set hist_control
	void history_hist_control_set(const char *value) {
		if (!value || !*value) {
			hist_control[0] = '\0';
			return;
		}

		strncpy(hist_control, value, 4095);
		hist_control[ft_strlen(value)] = '\0';
	}

	#pragma endregion

	#pragma region "Set Hist Ignore"

	// Set hist_ignore
	void history_hist_ignore_set(const char *value) {
		if (!value || !*value) {
			hist_ignore[0] = '\0';
			return;
		}

		strncpy(hist_ignore, value, 4095);
		hist_ignore[ft_strlen(value)] = '\0';
	}

	#pragma endregion

	#pragma region "Erase Dups"

		// Remove copies of the same line in the history
		static void erase_dups(const char *line) {
			if (!history || !length) return;

			size_t i = length;
			while (i-- > 0 && history[i]) {
				if (!strcmp(history[i]->line, line)) history_remove_position(i);
			}
		}

	#pragma endregion

	#pragma region "Hist Ignore"

		#pragma region "Free"

			// Free patterns array
			static void free_patterns(char **patterns) {
				if (!patterns) return;

				for (int i = 0; patterns[i]; ++i) free(patterns[i]);
				free(patterns);
			}

		#pragma endregion

		#pragma region "Split"

			// Split hist_ignore by ':'
			static char **split_patterns(char *hist_ignore) {
				if (!hist_ignore || !*hist_ignore) return (NULL);

				int count = 1;
				for (int i = 0; hist_ignore[i]; i++) {
					if (hist_ignore[i] == ':') count++;
				}

				char **patterns = calloc(count + 1, sizeof(char *));
				if (!patterns) return (NULL);

				int		i = 0;
				char	*colon, *start = hist_ignore;

				while ((colon = strchr(start, ':'))) {
					if (colon - start > 0) {
						patterns[i] = ft_substr(start, 0, colon - start);
						if (!patterns[i++]) return (free_patterns(patterns), NULL);
					}
					start = colon + 1;
				}
				if (*start) {
					patterns[i] = ft_strdup(start);
					if (!patterns[i]) return (free_patterns(patterns), NULL);
				}

				return (patterns);
			}

		#pragma endregion

		#pragma region "Check"

			// Checks whether the line should be ignored according to hist_ignore
			static int check_histignore(char *line) {
				if (!line || !*line || !hist_ignore[0]) return (0);

				char **patterns = split_patterns(hist_ignore);
				if (!patterns) return (0);

				int flags = PATTERN_DEFAULT;
				if (shell.options.extglob) flags |= PATTERN_EXTGLOB;

				for (int i = 0; patterns[i]; ++i) {
					if (!strcmp(patterns[i], "&")) {
						history_set_pos_last();
						HIST_ENTRY *entry = history_entry_current();
						if (entry && entry->line && !strcmp(line, entry->line)) {
							free_patterns(patterns);
							return (1);
						}
					} else if (pattern_match(patterns[i], line, flags)) {
						free_patterns(patterns);
						return (1);
					}
				}

				free_patterns(patterns);
				return (0);
			}

		#pragma endregion

	#pragma endregion

	#pragma region "Add"

		// Add an entry to the history
		int history_add(char *line, int force) {
			if (!line || !hist_size)			return (1);
			if (ft_isspace_s(line) && !force)	return (1);

			event++;
			int ignoredups = 0, ignorespace = 0, erasedups = 0;
			// Sobre una copia: ft_strtok escribe nulos en lo que recorre
			char control[sizeof(hist_control)];
			strcpy(control, hist_control);
			if (control[0] != '\0') {
				char *token = ft_strtok(control, ":", 30);
				while (token) {
					if (!strcmp(token, "ignoredups"))	ignoredups = 1;
					if (!strcmp(token, "ignorespace"))	ignorespace = 1;
					if (!strcmp(token, "erasedups"))	erasedups = 1;
					if (!strcmp(token, "ignoreboth"))	{ ignoredups = 1; ignorespace = 1; }
					token = ft_strtok(NULL, ":", 30);
				}
			}

			if (!force && check_histignore(line)) { added = 0; return (1); }
			if (!force && ignoredups && length && history && history[length - 1] && history[length - 1]->line && !strcmp(history[length - 1]->line, line)) { added = 0; return (1); }
			if (!force && ignorespace && isspace(*line)) { added = 0; return (1); }
			if (!force && erasedups) erase_dups(line);

			history_resize(0);
			if (length >= hist_size) {
				free(history[0]->line);
				free(history[0]);

				length--;
				memmove(&history[0], &history[1], length * sizeof(HIST_ENTRY *));

				first_cmd++;
			}

			history[length] = malloc(sizeof(HIST_ENTRY));
			history[length]->line = ft_strdup(line);
			history[length]->length = ft_strlen(line);
			history[length]->saved = 0;
			history[length++]->timestamp = time(NULL);
			history[length] = NULL;
			history_set_pos_last();
			added = 1;
			pushed = 0;
			begining = middle = 0;

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Remove"

	#pragma region "Position"

		// Remove the indicate entry by a position (n)
		void history_remove_position(size_t pos) {
			if (!history || !length || pos >= length) return;

			free(history[pos]->line);
			free(history[pos]);

			length--;
		    if (pos < length) {
				memmove(&history[pos], &history[pos + 1], (length - pos) * sizeof(HIST_ENTRY *));
			}		

			if (length && position >= length) { history_set_pos_last(); added = 0; }
		}

	#pragma endregion

	#pragma region "Offset Range"

		// Remove the indicated entries by an offset range (2 offset separated by '-'. ex: 5-20 or -35--25)
		void history_remove_offset_range(size_t start, size_t end) {
			if (!history || !length || start >= length || end >= length || start > end) return;

			for (size_t i = start; i <= end; ++i) {
				free(history[i]->line);
				free(history[i]);
			}

			size_t range_size = end - start + 1;
			if (end + 1 < length) {
				memmove(&history[start], &history[end + 1], (length - end - 1) * sizeof(HIST_ENTRY *));
			}
			length -= range_size;
			rewritten = 1;

			if (length && position >= length) { history_set_pos_last(); added = 0; }
			if (position == length) added = 0;
		}

	#pragma endregion

	#pragma region "Offset"

		// Remove the indicate entry by an offset (-n, n)
		int history_remove_offset(int offset) {
			if (!history || !length) return (1);

			size_t pos;
			if (offset < 0) {
				if ((size_t)(-offset) > length) return (1);
				pos = length + offset;
			} else {
				if (offset < (int)first_cmd || (size_t)(offset - first_cmd) >= length) return (1);
				pos = offset - first_cmd;
			}

			history_remove_position(pos);
			rewritten = 1;
			return (0);
		}

	#pragma endregion

	#pragma region "Current"

		// Remove the current entry
		void history_remove_current(int remove_event) {
			if (!history || !length || position >= length) return;

			history_remove_position(position);

			if (remove_event) event--;
		}

	#pragma endregion

	#pragma region "Last"

		// Remove the last entry (id added)
		void history_remove_last_if_added(int remove_event) {
			if (!history || !length || !added) return;

			history_set_pos_last();
			history_remove_current(remove_event);
			added = 0;
		}

		// history -s ha cambiado la última entrada: otro history -s o un history -p de la misma
		// orden no la borran, como hist_last_line_pushed de bash, aunque sigue contando como
		// añadida para fc
		void history_keep_last() {
			pushed = 1;
		}

		int history_last_pushed() {
			return (pushed);
		}

	#pragma endregion

#pragma endregion

#pragma region "Clear"

	// history -c: sin histappend, al salir el fichero quedará vacío, como en bash
	void history_forget() {
		history_clear();
		rewritten = 1;
	}

	// Clear all entries
	void history_clear() {
		if (history) {
			for (size_t i = 0; i < length; ++i) {
				if (history && history[i]) {
					if (history[i]->line) free(history[i]->line);
					free(history[i]);
					history[i] = NULL;
				}
			}

			free(history);
			history = NULL;
		}

		capacity = 10;
		first_cmd = 1;
		position = length = 0;
	}

#pragma endregion

#pragma region "Get"

	#pragma region "Entry"

		#pragma region "Position"

			// Return a pointer to the entry with the indicated position
			HIST_ENTRY *history_entry_position(size_t pos) {
				return ((history && pos < length) ? history[pos] : NULL);
			}

		#pragma endregion

		#pragma region "Offset"

			// Return a pointer to the entry with the indicated offset
			HIST_ENTRY *history_entry_offset(int offset) {
				if (!history || !length || !offset) return (NULL);

				size_t pos = 0;
				if (offset < 0) {
					if ((size_t)(-offset) > length) return (NULL);
					pos = length + offset;
				} else {
					if (offset < (int)first_cmd || (size_t)(offset - first_cmd) >= length) return (NULL);
					pos = offset - first_cmd;
				}

				return (history[pos]);
			}

		#pragma endregion

		#pragma region "Current"

			// Return a pointer to the current entry
			HIST_ENTRY *history_entry_current() {
				return ((history && position < length) ? history[position] : NULL);
			}

		#pragma endregion

		#pragma region "Last"

			// Return a pointer to the last entry if added
			HIST_ENTRY *history_entry_last_if_added() {
				if (!history || !length || !added) return (NULL);

				history_set_pos_last();
				return (history_entry_current());
			}

		#pragma endregion

	#pragma endregion

	#pragma region "Position"

		#pragma region "Current"

			// Return the current position in the history
			size_t history_position() {
				return (position);
			}

		#pragma endregion

		#pragma region "Offset"

			// Returns the position to the entry with the indicated offset
			size_t history_position_offset(int offset, size_t *out) {
				if (!history || !length || !offset || !out) return (1);

				if (offset < 0) {
					if ((size_t)(-offset) > length) return (1);
					*out = length + offset;
				} else {
					if (offset < (int)first_cmd || (size_t)(offset - first_cmd) >= length) return (1);
					*out = offset - first_cmd;
				}

				return (0);
			}

		#pragma endregion

		#pragma region "Query"

			// Returns the position to the entry which start by the indicated query
			size_t history_position_query(int offset, const char *query, size_t *out) {
				if (!history || !length || !query || !out) { *out = length; return (0); }

				size_t start;
				if (history_position_offset(offset, &start)) start = length -1;

				for (size_t i = start; i-- > 0; ) {
					if (!strncmp(history[i]->line, query, ft_strlen(query))) {
						*out = i;
						return (0);
					}
				}

				return (1);
			}

		#pragma endregion

	#pragma endregion

	#pragma region "Length"

		// Return the length of the history
		size_t history_length() {
			return (length);
		}

	#pragma endregion

	#pragma region "Event"

		// Return the event number (\#)
		size_t history_event() {
			return (event);
		}

	#pragma endregion

	#pragma region "HistCMD"

		// Return the next command number available (\! del prompt)
		size_t history_histcmd() {
			return (first_cmd + length);
		}

	#pragma endregion

#pragma endregion

#pragma region "Navigate"

	#pragma region "Previous"

		// Return the previous entry line
		char *history_prev() {
			if (!history || !shell.options.history || !hist_size || !length) return (NULL);

			if (position == length) position = length -1;
			if (begining) return (NULL);
			if (position > 0 && middle) position--;
			if (position == 0) begining = 1;
			middle = 1;

			return (history[position]->line);
		}

	#pragma endregion

	#pragma region "Next"

		// Return the next entry line
		char *history_next() {
			if (!history || !shell.options.history || !hist_size || !length) return (NULL);

			if (position == length) position = length -1;
			begining = 0; middle = 1;
			if (position >= length - 1) { middle = 0; return (NULL); }
			position++;

			return (history[position]->line);
		}

	#pragma endregion

	#pragma region "Set Position"

		// Set the position in the history
		void history_set_pos(size_t pos) {
			position = ft_min(ft_max(pos, 0), length - 1);
		}

		// Set the position in the history to the last entry
		void history_set_pos_last() {
			position = begining = middle = 0;
			position = (length) ? length - 1 : 0;
		}

	#pragma endregion

#pragma endregion

#pragma region "Print"

	#pragma region "Set Time Format"

		// Set timeformat for timestamp
		void history_hist_timeformat_set(const char *format) {
			if (!format || !*format) {
				hist_timeformat[0] = '\0';
				return;
			}

			strncpy(hist_timeformat, format, 4095);
			hist_timeformat[ft_strlen(format)] = '\0';
		}

	#pragma endregion

		// La marca de tiempo con HISTTIMEFORMAT; una entrada sin marca da ??, como en bash
		static void print_timestamp(const HIST_ENTRY *entry) {
			if (hist_timeformat[0] == '\0') return;

			char		time_buffer[128];
			struct tm	*tm_info = (entry->timestamp) ? localtime(&entry->timestamp) : NULL;
			if (!tm_info) {
				print(STDOUT_FILENO, "??", P_JOIN);
				return;
			}
			if (strftime(time_buffer, sizeof(time_buffer), hist_timeformat, tm_info) > 0) print(STDOUT_FILENO, time_buffer, P_JOIN);
		}

		int history_print_range(size_t start, size_t end, int reverse, int hide_pos) {
			if (!history || !length) return (1);
			if (start >= length) start = length - 1;
			if (end >= length) end = length - 1;
			if (start > end) return (1);

			print(STDOUT_FILENO, NULL, P_RESET);

			if (!reverse) {
				for (size_t i = start; i <= end && history[i]; ++i) {
					if (!hide_pos) {
						char *txt_line = ft_itoa(first_cmd + i);
						int spaces = 5 - ft_strlen(txt_line);
						while (spaces--) print(STDOUT_FILENO, " ", P_JOIN);
						print(STDOUT_FILENO, txt_line, P_FREE_JOIN);
						print(STDOUT_FILENO, "  ", P_JOIN);
					}

					print_timestamp(history[i]);

					print(STDOUT_FILENO, history[i]->line, P_JOIN);
					print(STDOUT_FILENO, "\n", P_JOIN);
				}
			} else {
				for (size_t i = end + 1; i > start && history[i - 1]; --i) {
					size_t idx = i - 1;
					if (!hide_pos) {
						char *txt_line = ft_itoa(first_cmd + idx);
						int spaces = 5 - ft_strlen(txt_line);
						while (spaces--) print(STDOUT_FILENO, " ", P_JOIN);
						print(STDOUT_FILENO, txt_line, P_FREE_JOIN);
						print(STDOUT_FILENO, "  ", P_JOIN);
					}

					print_timestamp(history[idx]);

					print(STDOUT_FILENO, history[idx]->line, P_JOIN);
					print(STDOUT_FILENO, "\n", P_JOIN);
				}
			}

			print(STDOUT_FILENO, NULL, P_PRINT);

			return (0);
		}

	#pragma region "Print"

		// Print all entries
		int history_print(size_t offset, int hide_pos) {
			if (!history || !length) return (1);
			if (offset > length) offset = length;

			print(STDOUT_FILENO, NULL, P_RESET);

			for (size_t i = length - offset; i < length && history[i]; ++i) {
				if (!hide_pos) {
					char *txt_line = ft_itoa(first_cmd + i);
					int spaces = 5 - ft_strlen(txt_line);
					while (spaces--) print(STDOUT_FILENO, " ", P_JOIN);
					print(STDOUT_FILENO, txt_line, P_FREE_JOIN);
					print(STDOUT_FILENO, "  ", P_JOIN);
				}

				print_timestamp(history[i]);

				print(STDOUT_FILENO, history[i]->line, P_JOIN);
				print(STDOUT_FILENO, "\n", P_JOIN);
			}

			print(STDOUT_FILENO, NULL, P_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Initialize"

	// Las variables de bash y el fichero, solo en modo interactivo y después del fichero de inicio,
	// como bash
	int history_initialize() {
		char *value = NULL;
		if ((value = variable_scalar_get(shell.env, "HISTFILE")))		history_file_set(value);
		if ((value = variable_scalar_get(shell.env, "HISTSIZE")))		history_size_set(atol(value), HIST_MEM);
		if ((value = variable_scalar_get(shell.env, "HISTFILESIZE")))	history_size_set(atol(value), HIST_FILE);
		if ((value = variable_scalar_get(shell.env, "HISTTIMEFORMAT")))	history_hist_timeformat_set(value);
		if ((value = variable_scalar_get(shell.env, "HISTCONTROL")))	history_hist_control_set(value);
		if ((value = variable_scalar_get(shell.env, "HISTIGNORE")))		history_hist_ignore_set(value);

		history_read(NULL);
		return (0);
	}

#pragma endregion
