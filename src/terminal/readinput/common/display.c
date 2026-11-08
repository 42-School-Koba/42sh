#pragma region "Includes"

	// wcwidth es de X/Open
	#define _XOPEN_SOURCE 700

	#include "terminal/terminal.h"
	#include "terminal/readinput/display.h"
	#include "terminal/readinput/readinput.h"

	#include <errno.h>
	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>
	#include <termcap.h>
	#include <unistd.h>
	#include <wchar.h>

#pragma endregion

// La línea en edición es el prompt seguido del texto del buffer. Se guarda lo último que se
// ha pintado y, en cada tecla, se repinta desde el primer carácter que ha cambiado hasta el
// final, se borra lo que sobra con cd y se vuelve a la posición del cursor. El cursor se mueve
// siempre de forma relativa, contando filas y columnas desde la posición conocida, y todo se
// envía al terminal en un único write().
//
// Reglas de salto de fila, como xterm, VTE o el terminal de VS Code:
//	- Un carácter ancho que no cabe en lo que queda de fila deja esas columnas vacías y pasa a
//	  la fila siguiente.
//	- Al escribir en la última columna, con las capacidades am y xn, el cursor se queda en esa
//	  columna con el salto pendiente: el siguiente carácter imprimible salta de fila. Sin xn, el
//	  terminal salta en el momento. Sin am, no salta nunca y hay que hacerlo a mano.

#pragma region "Variables"

	// Capacidades de termcap, cargadas una sola vez. Las que faltan valen NULL
	typedef struct s_caps {
		const char	*carriage_return;	// cr
		const char	*up;				// up
		const char	*down;				// do
		const char	*right;				// nd
		const char	*left;				// le
		const char	*up_n;				// UP
		const char	*down_n;			// DO
		const char	*right_n;			// RI
		const char	*left_n;			// LE
		const char	*clear_end;			// cd
		const char	*clear_line;		// ce
		const char	*clear_screen;		// cl
		const char	*bell;				// bl
		int			auto_margin;		// am
		int			eat_newline;		// xn
		int			loaded;
	} t_caps;

	// Lo que se envía al terminal en la tecla en curso
	typedef struct s_output {
		char		*value;
		size_t		len;
		size_t		capacity;
	} t_output;

	// Posición en pantalla. Las filas cuentan desde la del principio del prompt.
	// col == columnas es el salto pendiente tras escribir en la última columna
	typedef struct s_position {
		size_t		row;
		size_t		col;
		int			wrapped;			// se ha llegado aquí saltando de fila al final de una
	} t_position;

	// Lo que hay pintado en el terminal
	typedef struct s_screen {
		char		*prompt;			// prompt de la línea en edición
		char		*shown_prompt;		// prompt pintado, o NULL si no hay nada pintado
		char		*shown_text;
		size_t		shown_len;
		size_t		origin;				// columna en la que empieza el prompt
		t_position	cursor;				// posición del cursor del terminal
	} t_screen;

	// La línea que se pinta: el prompt, con secuencias de escape de ancho 0, y el texto
	typedef struct s_line {
		const char	*prompt;
		size_t		prompt_len;
		const char	*text;
		size_t		text_len;
	} t_line;

	typedef enum e_cell_kind {
		CELL_CHAR,						// ocupa columnas
		CELL_ZERO,						// se escribe sin mover el cursor: colores, combinantes
		CELL_TAB,
		CELL_NEWLINE
	} t_cell_kind;

	// Un carácter de la línea tal como se pinta
	typedef struct s_cell {
		t_cell_kind	kind;
		size_t		bytes;				// bytes que ocupa en la línea
		size_t		width;				// columnas, en CELL_CHAR
		const char	*out;				// lo que se escribe
		size_t		out_len;
		char		visible[8];			// ^X o \ooo, cuando no se escribe tal cual
	} t_cell;

	static t_caps	g_caps;
	static t_output	g_output;
	static t_screen	g_screen;

#pragma endregion

#pragma region "Capabilities"

	// tgetstr guarda las cadenas en el área que se le pasa, que dura todo el programa
	static void load_caps(void) {
		static char	area[2048];
		char		*free_area = area;

		if (g_caps.loaded) return;
		g_caps.loaded = 1;
		g_caps.carriage_return = tgetstr("cr", &free_area);
		g_caps.up = tgetstr("up", &free_area);
		g_caps.down = tgetstr("do", &free_area);
		g_caps.right = tgetstr("nd", &free_area);
		g_caps.left = tgetstr("le", &free_area);
		g_caps.up_n = tgetstr("UP", &free_area);
		g_caps.down_n = tgetstr("DO", &free_area);
		g_caps.right_n = tgetstr("RI", &free_area);
		g_caps.left_n = tgetstr("LE", &free_area);
		g_caps.clear_end = tgetstr("cd", &free_area);
		g_caps.clear_line = tgetstr("ce", &free_area);
		g_caps.clear_screen = tgetstr("cl", &free_area);
		g_caps.bell = tgetstr("bl", &free_area);
		g_caps.auto_margin = tgetflag("am");
		g_caps.eat_newline = tgetflag("xn");
		if (!g_caps.carriage_return) g_caps.carriage_return = "\r";
		if (!g_caps.down) g_caps.down = "\n";
		if (!g_caps.bell) g_caps.bell = "\a";
	}

	static size_t columns(void) {
		if (terminal.cols < 2) return (80);
		return (terminal.cols);
	}

#pragma endregion

#pragma region "Output"

	#pragma region "Append"

		static void out_append(const char *value, size_t len) {
			if (!value || !len) return;

			if (g_output.len + len > g_output.capacity) {
				size_t capacity = g_output.capacity;
				if (!capacity) capacity = 1024;
				while (g_output.len + len > capacity) capacity *= 2;

				char *grown = realloc(g_output.value, capacity);
				if (!grown) return;
				g_output.value = grown;
				g_output.capacity = capacity;
			}

			memcpy(g_output.value + g_output.len, value, len);
			g_output.len += len;
		}

		static void out_string(const char *value) {
			if (value) out_append(value, strlen(value));
		}

	#pragma endregion

	#pragma region "Flush"

		// Envía todo lo acumulado con un único write(), salvo que el terminal acepte menos
		void display_flush(void) {
			size_t done = 0;

			while (done < g_output.len) {
				ssize_t written = write(STDOUT_FILENO, g_output.value + done, g_output.len - done);
				if (written < 0 && errno == EINTR) continue;
				if (written <= 0) break;
				done += written;
			}
			g_output.len = 0;
		}

	#pragma endregion

	#pragma region "Beep"

		// El aviso sale en el mismo write() que el repintado de la tecla
		void display_beep(void) {
			load_caps();
			out_string(g_caps.bell);
		}

	#pragma endregion

#pragma endregion

#pragma region "Cells"

	#pragma region "Width"

		// Ancho en columnas del carácter UTF-8 de value, y sus bytes. Un byte que no forma un
		// carácter válido cuenta como uno de ancho 4, porque se muestra como \ooo
		size_t display_char_width(const char *value, size_t len, size_t *bytes) {
			mbstate_t	state;
			wchar_t		wide;

			memset(&state, 0, sizeof(state));
			size_t read = mbrtowc(&wide, value, len, &state);
			if (read == (size_t)-1 || read == (size_t)-2 || read == 0) {
				*bytes = 1;
				return (4);
			}

			*bytes = read;
			int width = wcwidth(wide);
			if (width < 0) return (1);
			return ((size_t)width);
		}

	#pragma endregion

	#pragma region "Character"

		// Un carácter UTF-8. Los combinantes tienen ancho 0 y se pintan sobre el anterior
		static void char_cell(const char *value, size_t len, t_cell *cell) {
			size_t bytes;
			size_t width = display_char_width(value, len, &bytes);

			cell->bytes = bytes;
			cell->out = value;
			cell->out_len = bytes;
			cell->width = width;
			cell->kind = CELL_CHAR;
			if (!width) cell->kind = CELL_ZERO;

			// Un byte suelto se muestra como \ooo, como hace readline
			if (bytes == 1 && width == 4) {
				snprintf(cell->visible, sizeof(cell->visible), "\\%03o", (unsigned char)value[0]);
				cell->out = cell->visible;
				cell->out_len = 4;
			}
		}

	#pragma endregion

	#pragma region "Escape"

		// Bytes de una secuencia de escape del prompt: CSI como los colores, OSC como el título,
		// o ESC y un carácter
		static size_t escape_length(const char *value, size_t len) {
			size_t i = 2;

			if (len < 2) return (len);
			if (value[1] == '[') {
				while (i < len && !((unsigned char)value[i] >= 0x40 && (unsigned char)value[i] <= 0x7E)) i++;
				if (i < len) i++;
				return (i);
			}
			if (value[1] == ']') {
				while (i < len && value[i] != '\a' && !(value[i] == '\033' && i + 1 < len && value[i + 1] == '\\')) i++;
				if (i < len && value[i] == '\a')	i++;
				else if (i < len)				i += 2;
				return (i);
			}

			return (2);
		}

	#pragma endregion

	#pragma region "Prompt Cell"

		// En el prompt, las secuencias de escape y lo que va entre \001 y \002 no ocupan columnas
		static void prompt_cell(const char *value, size_t len, t_cell *cell) {
			unsigned char c = value[0];

			cell->kind = CELL_ZERO;
			cell->out = value;
			cell->bytes = 1;
			cell->out_len = 1;
			cell->width = 0;

			if (c == '\001') {
				size_t end = 1;
				while (end < len && value[end] != '\002') end++;
				cell->out = value + 1;
				cell->out_len = end - 1;
				cell->bytes = end + (end < len);
			}
			else if (c == '\033') {
				cell->bytes = escape_length(value, len);
				cell->out_len = cell->bytes;
			}
			else if (c == '\n')				cell->kind = CELL_NEWLINE;
			else if (c == '\t')				cell->kind = CELL_TAB;
			else if (c >= 0x20 && c != 0x7F)	char_cell(value, len, cell);
		}

	#pragma endregion

	#pragma region "Text Cell"

		// En el texto, los caracteres de control se muestran como ^X
		static void text_cell(const char *value, size_t len, t_cell *cell) {
			unsigned char c = value[0];

			cell->bytes = 1;
			cell->width = 0;
			if (c == '\n')			{ cell->kind = CELL_NEWLINE; return; }
			if (c == '\t')			{ cell->kind = CELL_TAB; return; }
			if (c >= 0x20 && c != 0x7F) {
				char_cell(value, len, cell);
				return;
			}

			cell->kind = CELL_CHAR;
			cell->width = 2;
			cell->visible[0] = '^';
			cell->visible[1] = c ^ 0x40;
			cell->out = cell->visible;
			cell->out_len = 2;
		}

	#pragma endregion

	#pragma region "Next"

		// La celda que empieza en la posición offset de la línea
		static void next_cell(const t_line *line, size_t offset, t_cell *cell) {
			if (offset < line->prompt_len)	prompt_cell(line->prompt + offset, line->prompt_len - offset, cell);
			else							text_cell(line->text + offset - line->prompt_len, line->text_len - (offset - line->prompt_len), cell);
		}

	#pragma endregion

#pragma endregion

#pragma region "Layout"

	#pragma region "Advance"

		// Avanza width columnas en la fila. Al llegar al final, el salto queda pendiente con am y
		// xn, ocurre en el momento solo con am, y hay que hacerlo a mano sin am
		static void advance(t_position *position, size_t width, int emit) {
			size_t width_limit = columns();

			position->col += width;
			position->wrapped = 0;
			if (position->col < width_limit) return;

			position->col = width_limit;
			position->wrapped = 1;
			if (g_caps.auto_margin && g_caps.eat_newline) return;

			if (!g_caps.auto_margin && emit) out_string("\r\n");
			position->row++;
			position->col = 0;
		}

	#pragma endregion

	#pragma region "Spaces"

		static void spaces(t_position *position, size_t count, int emit) {
			if (emit) for (size_t i = 0; i < count; ++i) out_append(" ", 1);
			advance(position, count, emit);
		}

	#pragma endregion

	#pragma region "Place"

		// Coloca la celda en la posición y la deja tras ella. Con emit, escribe lo necesario
		static void place_cell(t_position *position, const t_cell *cell, int emit) {
			size_t width_limit = columns();

			if (cell->kind == CELL_ZERO) {
				if (emit) out_append(cell->out, cell->out_len);
				return;
			}

			if (cell->kind == CELL_NEWLINE) {
				if (emit && position->col < width_limit) out_string(g_caps.clear_line);
				if (emit && !(position->wrapped && position->col == 0)) out_string("\r\n");
				if (position->wrapped && position->col == 0) {
					position->wrapped = 0;
					return;
				}
				position->row++;
				position->col = 0;
				position->wrapped = 0;
				return;
			}

			// El salto pendiente se resuelve solo al escribir el siguiente carácter
			if (position->col == width_limit) {
				position->row++;
				position->col = 0;
			}

			size_t width = cell->width;
			if (cell->kind == CELL_TAB) {
				width = 8 - position->col % 8;
				if (width > width_limit - position->col) width = width_limit - position->col;
				spaces(position, width, emit);
				return;
			}

			// Un carácter ancho que no cabe deja la fila con espacios y pasa a la siguiente
			if (width > width_limit) width = width_limit;
			if (position->col + width > width_limit) {
				spaces(position, width_limit - position->col, emit);
				if (position->col == width_limit) {
					position->row++;
					position->col = 0;
				}
			}

			if (emit) out_append(cell->out, cell->out_len);
			advance(position, width, emit);
		}

	#pragma endregion

	#pragma region "Normalize"

		// Una posición con el salto pendiente es, para el cursor, el principio de la fila siguiente
		static t_position normalize(t_position position) {
			if (position.col < columns()) return (position);

			position.row++;
			position.col = 0;
			return (position);
		}

	#pragma endregion

#pragma endregion

#pragma region "Cursor"

	#pragma region "Repeat"

		// Un movimiento de count pasos, con la capacidad con parámetro si existe
		static void move_steps(const char *single, const char *with_count, size_t count) {
			if (!count) return;
			if (with_count && count > 1) {
				out_string(tgoto(with_count, 0, (int)count));
				return;
			}
			if (!single) return;
			while (count--) out_string(single);
		}

	#pragma endregion

	#pragma region "Move"

		// Mueve el cursor del terminal a la posición, siempre de forma relativa
		static void move_to(t_position target) {
			t_position	*cursor = &g_screen.cursor;
			size_t		from_col = cursor->col;

			if (from_col >= columns()) from_col = columns() - 1;
			if (target.row < cursor->row)	move_steps(g_caps.up, g_caps.up_n, cursor->row - target.row);
			if (target.row > cursor->row)	move_steps(g_caps.down, g_caps.down_n, target.row - cursor->row);

			// do suele ser un salto de línea, que en modo crudo, sin OPOST, conserva la columna
			if (target.col == 0 && from_col != 0)	out_string(g_caps.carriage_return);
			else if (target.col < from_col)		move_steps(g_caps.left, g_caps.left_n, from_col - target.col);
			else if (target.col > from_col)		move_steps(g_caps.right, g_caps.right_n, target.col - from_col);

			cursor->row = target.row;
			cursor->col = target.col;
			cursor->wrapped = 0;
		}

	#pragma endregion

#pragma endregion

#pragma region "Draw"

	#pragma region "Difference"

		// Primer byte en el que la línea difiere de lo pintado
		static size_t first_difference(const t_line *line) {
			const char	*shown_prompt = g_screen.shown_prompt;
			size_t		shown_prompt_len = strlen(shown_prompt);
			size_t		i = 0;

			while (i < line->prompt_len && i < shown_prompt_len && line->prompt[i] == shown_prompt[i]) i++;
			if (i < line->prompt_len || i < shown_prompt_len) return (i);

			size_t j = 0;
			while (j < line->text_len && j < g_screen.shown_len && line->text[j] == g_screen.shown_text[j]) j++;
			return (line->prompt_len + j);
		}

	#pragma endregion

	#pragma region "Start Of Change"

		// Indica si en offset empieza una celda de ancho 0, como un combinante
		static int zero_cell_at(const t_line *line, size_t offset) {
			t_cell cell;

			if (!line || offset >= line->prompt_len + line->text_len) return (0);
			next_cell(line, offset, &cell);
			return (cell.kind == CELL_ZERO);
		}

		// Recorre la línea hasta la celda que contiene el primer cambio y devuelve dónde empieza.
		// Se empieza en el carácter visible anterior si ahí hay un salto pendiente, para que el
		// terminal salte de fila por sí mismo, y si la celda que cambia es de ancho 0, porque el
		// terminal la ha unido al carácter anterior y solo se borra escribiéndolo otra vez.
		// También apunta la posición del cursor si está antes
		static size_t start_of_change(const t_line *line, const t_line *shown, size_t change, size_t cursor, t_position *start, t_position *cursor_position, int *cursor_found) {
			t_position	position = { 0, g_screen.origin, 0 };
			t_position	visible_position = position;
			size_t		total = line->prompt_len + line->text_len;
			size_t		offset = 0;
			size_t		visible_offset = 0;
			int			pending_back = (change < total || change < line->prompt_len + g_screen.shown_len);
			t_cell		cell;

			while (offset < total) {
				next_cell(line, offset, &cell);
				if (offset + cell.bytes > change) break;
				if (!*cursor_found && cursor < offset + cell.bytes) {
					*cursor_position = position;
					*cursor_found = 1;
				}
				if (cell.kind != CELL_ZERO) {
					visible_offset = offset;
					visible_position = position;
				}
				place_cell(&position, &cell, 0);
				offset += cell.bytes;
			}

			int zero_change = (zero_cell_at(line, offset) || zero_cell_at(shown, offset));
			if (pending_back && (position.col == columns() || zero_change) && offset > 0) {
				*start = visible_position;
				if (*cursor_found && cursor >= visible_offset) *cursor_found = 0;
				return (visible_offset);
			}

			*start = position;
			return (offset);
		}

	#pragma endregion

	#pragma region "Save"

		static void save_shown(const t_line *line) {
			free(g_screen.shown_prompt);
			free(g_screen.shown_text);

			g_screen.shown_prompt = malloc(line->prompt_len + 1);
			g_screen.shown_text = malloc(line->text_len + 1);
			if (!g_screen.shown_prompt || !g_screen.shown_text) {
				free(g_screen.shown_prompt);
				free(g_screen.shown_text);
				g_screen.shown_prompt = NULL;
				g_screen.shown_text = NULL;
				return;
			}

			memcpy(g_screen.shown_prompt, line->prompt, line->prompt_len);
			g_screen.shown_prompt[line->prompt_len] = '\0';
			memcpy(g_screen.shown_text, line->text, line->text_len);
			g_screen.shown_text[line->text_len] = '\0';
			g_screen.shown_len = line->text_len;
		}

	#pragma endregion

	#pragma region "Paint"

		// Pinta la línea desde lo que ha cambiado y deja el cursor del terminal en la posición
		// cursor, contada en bytes desde el principio del prompt. Devuelve la posición del final
		static t_position paint(const t_line *line, size_t cursor) {
			size_t		total = line->prompt_len + line->text_len;
			size_t		change = 0;
			int			identical = 0;
			int			cursor_found = 0;
			t_position	position;
			t_position	cursor_position;

			t_line		shown;
			t_line		*shown_line = NULL;

			load_caps();
			if (g_screen.shown_prompt) {
				change = first_difference(line);
				identical = (change == total && g_screen.shown_len == line->text_len && strlen(g_screen.shown_prompt) == line->prompt_len);
				shown.prompt = g_screen.shown_prompt;
				shown.prompt_len = strlen(g_screen.shown_prompt);
				shown.text = g_screen.shown_text;
				shown.text_len = g_screen.shown_len;
				shown_line = &shown;
			}

			size_t offset = start_of_change(line, shown_line, change, cursor, &position, &cursor_position, &cursor_found);
			if (!identical) move_to(normalize(position));

			t_cell cell;
			while (offset < total) {
				next_cell(line, offset, &cell);
				if (!cursor_found && cursor < offset + cell.bytes) {
					cursor_position = position;
					cursor_found = 1;
				}
				place_cell(&position, &cell, !identical);
				offset += cell.bytes;
			}
			if (!cursor_found) cursor_position = position;

			// Con el salto pendiente al final, un espacio fuerza el salto y deja la fila creada
			t_position end = position;
			if (!identical) {
				if (position.col == columns()) {
					out_string(" ");
					out_string(g_caps.carriage_return);
					end.row++;
					end.col = 0;
				}
				out_string(g_caps.clear_end);
				g_screen.cursor = end;
				save_shown(line);
			}

			move_to(normalize(cursor_position));
			return (end);
		}

	#pragma endregion

	#pragma region "Draw"

		// Pinta un prompt y un texto cualesquiera. El cursor se cuenta en bytes desde el principio
		// del prompt, así que también puede estar dentro de él, como en la búsqueda con Ctrl+R
		void display_draw(const char *prompt, const char *text, size_t text_len, size_t cursor) {
			t_line line;

			if (!prompt) prompt = "";
			if (!text) text_len = 0;
			line.prompt = prompt;
			line.prompt_len = strlen(prompt);
			line.text = text;
			if (!text) line.text = "";
			line.text_len = text_len;

			paint(&line, cursor);
			display_flush();
		}

	#pragma endregion

	#pragma region "Refresh"

		// La línea en edición: el prompt actual y el buffer, con el cursor en su posición
		void display_refresh(void) {
			const char *prompt = g_screen.prompt;

			if (!prompt) prompt = "";
			if (!buffer.value) {
				display_flush();
				return;
			}
			display_draw(prompt, buffer.value, buffer.length, strlen(prompt) + buffer.position);
		}

	#pragma endregion

#pragma endregion

#pragma region "Lifecycle"

	#pragma region "Forget"

		static void forget_shown(void) {
			free(g_screen.shown_prompt);
			free(g_screen.shown_text);
			g_screen.shown_prompt = NULL;
			g_screen.shown_text = NULL;
			g_screen.shown_len = 0;
		}

	#pragma endregion

	#pragma region "Column"

		// Columna actual del cursor, preguntada al terminal. Solo se usa al empezar una línea
		static size_t query_column(void) {
			char	reply[32];
			char	*query = tgetstr("u7", NULL);
			size_t	column = 0;

			if (!query) return (0);
			write(STDOUT_FILENO, query, strlen(query));

			memset(reply, 0, sizeof(reply));
			if (read(STDIN_FILENO, reply, sizeof(reply) - 1) <= 0) return (0);

			char *separator = strchr(reply, ';');
			if (separator) column = (size_t)atoi(separator + 1);

			if (column) column--;
			if (column >= columns()) column = 0;
			return (column);
		}

	#pragma endregion

	#pragma region "Start"

		// Empieza una línea nueva donde esté el cursor, con su prompt
		void display_start(const char *prompt) {
			load_caps();
			display_set_prompt(prompt);
			forget_shown();

			g_screen.origin = query_column();
			g_screen.cursor.row = 0;
			g_screen.cursor.col = g_screen.origin;
			g_screen.cursor.wrapped = 0;
		}

	#pragma endregion

	#pragma region "Set Prompt"

		// Cambia el prompt de la línea en edición, como (arg: 3) en vi. Se pinta en el siguiente repintado
		void display_set_prompt(const char *prompt) {
			char *copy = NULL;

			if (prompt) copy = strdup(prompt);
			free(g_screen.prompt);
			g_screen.prompt = copy;
		}

	#pragma endregion

	#pragma region "Finish"

		// Termina la línea: la pinta entera con tail detrás, como ^C, y deja el cursor al principio
		// de la fila siguiente. Si el texto llena la última fila, esa fila nueva ya existe
		void display_finish(const char *tail) {
			const char	*prompt = g_screen.prompt;
			const char	*text = "";
			size_t		text_len = 0;
			t_line		line;

			if (!prompt) prompt = "";
			if (!tail) tail = "";
			if (buffer.value) {
				text = buffer.value;
				text_len = buffer.length;
			}

			char *full = malloc(text_len + strlen(tail) + 1);
			if (!full) return;
			memcpy(full, text, text_len);
			memcpy(full + text_len, tail, strlen(tail) + 1);

			line.prompt = prompt;
			line.prompt_len = strlen(prompt);
			line.text = full;
			line.text_len = text_len + strlen(tail);

			size_t		total = line.prompt_len + line.text_len;
			t_position	end = paint(&line, total);
			if (!end.wrapped) out_string("\r\n");
			display_flush();

			free(full);
			forget_shown();
		}

	#pragma endregion

	#pragma region "Clear Screen"

		// Ctrl+L: limpia la pantalla. La línea se vuelve a pintar entera arriba del todo
		void display_clear_screen(void) {
			load_caps();
			if (g_caps.clear_screen)	out_string(g_caps.clear_screen);
			else						out_string("\033[H\033[2J");

			forget_shown();
			g_screen.origin = 0;
			g_screen.cursor.row = 0;
			g_screen.cursor.col = 0;
			g_screen.cursor.wrapped = 0;
		}

	#pragma endregion

#pragma endregion
