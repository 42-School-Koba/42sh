#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "terminal/readinput/display.h"
	#include "terminal/readinput/history.h"
	#include "terminal/readinput/killring.h"
	#include "terminal/readinput/prompt.h"
	#include "terminal/readinput/readinput.h"
	#include "terminal/readinput/termcaps.h"
	#include "internal/shell.h"
	#include "executor/jobs.h"
	#include "parser/lexer.h"
	#include "utils/utils.h"

	#include <poll.h>

#pragma endregion

#pragma region "Variables"

	t_buffer	buffer;
	char		*term_prompt;
	int			raw_mode;
	int			vi_mode;

	static int	paste_mode;
	static int	quote_next;			// Ctrl+V: la tecla siguiente entra tal cual
	static int	plain_line;			// read -e: sin expansión del historial
	static char	*g_initial;			// read -i: el texto con el que empieza la línea

#pragma endregion

#pragma region "Raw Mode"

	#pragma region "Enable"

		static void enable_raw_mode() {
			raw_mode = 1;
			tcgetattr(STDIN_FILENO, &terminal.term);
			terminal_initialize();

			struct termios raw = terminal.term;
			raw.c_lflag &= ~(ECHO | ICANON | ISIG | IEXTEN);			//	Disable echo (ECHO), canonical mode (ICANON), signals (ISIG), and extended input processing (IEXTEN)
			raw.c_iflag &= ~(BRKINT | ICRNL | INPCK | ISTRIP | IXON);	//	Disable break interrupt (BRKINT), carriage return to newline conversion (ICRNL), parity check (INPCK), stripping of eighth bit (ISTRIP), and software flow control (IXON)
			// La salida sigue procesándose, como en readline: \n es \r\n. Así lo que escriben
			// mientras se edita los trabajos en segundo plano no sale en escalera
			raw.c_oflag |= OPOST | ONLCR;
			raw.c_oflag &= ~(OCRNL | ONOCR | ONLRET);
			raw.c_cc[VMIN] = 1;											//	Read at least 1 character before returning
			raw.c_cc[VTIME] = 0;										//	No timeout for read

			// TCSADRAIN y no TCSAFLUSH: lo que se haya escrito mientras tanto no se tira
			tcsetattr(STDIN_FILENO, TCSADRAIN, &raw);
		}

	#pragma endregion

	#pragma region "Disable"

		void disable_raw_mode() {
			if (raw_mode) {
				raw_mode = 0;
				if (paste_mode) display_paste_mode(0);
				paste_mode = 0;
				display_flush();
				tcsetattr(STDIN_FILENO, TCSADRAIN, &terminal.term);
				free(term_prompt); term_prompt = NULL;
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "Swap Chars"

	// Ctrl+T de emacs y vi: intercambia el carácter de antes del cursor con el del cursor y avanza.
	// Al final de la línea, los dos últimos, como readline. Cuenta caracteres, no columnas, y las
	// secuencias UTF-8 inválidas pueden ser largas, así que se copian en memoria dinámica.
	// Devuelve 0 si no hay dos caracteres que intercambiar
	int buffer_swap_chars(void) {
		size_t right = buffer.position;
		if (right == buffer.length) right = char_prev(right, buffer.value);
		if (right == 0) return (0);

		size_t left = char_prev(right, buffer.value);
		size_t end = right + 1;
		while (end < buffer.length && ((unsigned char)buffer.value[end] & 0xC0) == 0x80) end++;

		size_t	left_len = right - left;
		char	*temp = malloc(left_len);
		if (!temp) return (0);

		undo_push(0);
		memcpy(temp, &buffer.value[left], left_len);
		memmove(&buffer.value[left], &buffer.value[right], end - right);
		memcpy(&buffer.value[left + end - right], temp, left_len);
		free(temp);
		buffer.position = end;
		return (1);
	}

#pragma endregion

#pragma region "Buffer"

	#pragma region "Insert"

		// Mete len bytes en position, sin mover el cursor. Devuelve 0 si no hay memoria
		int buffer_insert(size_t position, const char *text, size_t len) {
			if (!buffer.value || position > buffer.length) return (0);

			while (buffer.length + len + 1 >= buffer.size) {
				char *grown = realloc(buffer.value, buffer.size * 2);
				if (!grown) return (0);
				buffer.value = grown;
				buffer.size *= 2;
			}
			memmove(&buffer.value[position + len], &buffer.value[position], buffer.length - position);
			memcpy(&buffer.value[position], text, len);
			buffer.length += len;
			buffer.value[buffer.length] = '\0';
			return (1);
		}

	#pragma endregion

	#pragma region "Remove"

		// Quita lo que va de start a end, sin mover el cursor
		void buffer_remove(size_t start, size_t end) {
			if (end > buffer.length) end = buffer.length;
			if (start >= end) return;

			memmove(&buffer.value[start], &buffer.value[end], buffer.length - end);
			buffer.length -= end - start;
			buffer.value[buffer.length] = '\0';
		}

	#pragma endregion

#pragma endregion

#pragma region "Quoted Insert"

	// Ctrl+V en emacs y en el modo inserción de vi: la tecla siguiente entra tal cual
	void readinput_quote_next(void) {
		quote_next = 1;
	}

	// Inserta la tecla leída tal cual, con todos sus bytes: Tab da un tabulador, Enter un ^M y
	// una flecha su secuencia de escape, como en readline. Ctrl+Espacio da un NUL, que cortaría
	// la línea, y no se inserta
	static void quoted_insert(void) {
		if (!buffer.key.len || !buffer.key.bytes[0]) { display_beep(); return; }

		undo_push(1);
		if (buffer_insert(buffer.position, (const char *)buffer.key.bytes, buffer.key.len))
			buffer.position += buffer.key.len;
	}

#pragma endregion

#pragma region "ReadInput"

	#pragma region "Redisplay"

		// Tras cada tecla se pinta lo que haya cambiado: la búsqueda con Ctrl+R o la línea
		static void redisplay() {
			if (hist_searching)	history_search_redisplay();
			else				display_refresh();
		}

	#pragma endregion

	#pragma region "Notify"

		// set -b: un trabajo en segundo plano ha terminado o se ha detenido mientras se edita. La
		// línea se cierra, el aviso sale con el terminal en modo normal y la línea se vuelve a pintar
		// debajo, como bash
		static void notify_now(void) {
			struct termios raw;

			if (!jobs_need_notify()) return;
			display_finish("");
			tcgetattr(STDIN_FILENO, &raw);
			tcsetattr(STDIN_FILENO, TCSADRAIN, &terminal.term);
			jobs_notify();
			tcsetattr(STDIN_FILENO, TCSADRAIN, &raw);
			display_restart();
			redisplay();
		}

	#pragma endregion

	#pragma region "New Line"

		// Vuelve a empezar la edición en una línea nueva con el prompt y el buffer actual
		static void restart_line() {
			display_start(term_prompt);
			display_refresh();
		}

	#pragma endregion

	#pragma region "Reset Buffer"

		static void reset_buffer() {
			free(buffer.value);
			buffer.size = 1024;
			buffer.position = buffer.length = 0;
			buffer.value = calloc(buffer.size, sizeof(char));
		}

	#pragma endregion

	#pragma region "History Expansion"

		// Expande !! y compañía al aceptar la línea. Devuelve 1 si hay que seguir editando
		static int history_expansion() {
			if (!shell.options.histexpand || !buffer.value || !buffer.value[0]) return (0);

			char	*original = ft_strdup(buffer.value);
			int		result;

			// Con histverify, la línea expandida se vuelve a editar en lugar de ejecutarse
			if (shell.options.histverify) {
				result = expand_history(&buffer.value, 0);
				if (result == 1) {
					free(original);
					buffer.position = buffer.size = buffer.length = ft_strlen(buffer.value);
					restart_line();
					return (1);
				}
			} else {
				result = expand_history(&buffer.value, 1);
				write(STDOUT_FILENO, "\r", 1);
			}

			if (result != 2) {
				free(original);
				return (0);
			}

			// Evento no encontrado: con histreedit se recupera la línea para corregirla
			write(STDOUT_FILENO, "\r", 1);
			if (shell.options.histreedit) {
				free(buffer.value);
				buffer.value = original;
				buffer.position = buffer.size = buffer.length = ft_strlen(buffer.value);
			} else {
				free(original);
				reset_buffer();
			}
			restart_line();
			return (1);
		}

	#pragma endregion

	#pragma region "Paste"

		// Lo pegado entra tal cual en el buffer, como un solo paso de deshacer. Los saltos de línea
		// del terminal, \r o \r\n, pasan a ser \n: no ejecutan nada hasta pulsar Enter
		static void insert_paste(void) {
			char	*text = buffer.key.paste;
			size_t	len = 0;

			buffer.key.paste = NULL;
			for (size_t i = 0; i < buffer.key.paste_len; ++i) {
				if (text[i] == '\r') {
					text[len++] = '\n';
					if (i + 1 < buffer.key.paste_len && text[i + 1] == '\n') i++;
				}
				else text[len++] = text[i];
			}
			if (!len || !buffer.value) {
				free(text);
				return;
			}

			undo_push(0);
			if (buffer_insert(buffer.position, text, len)) buffer.position += len;
			free(text);

			// En el modo comando de vi, el cursor se queda sobre el último carácter
			if (shell.options.vi && vi_mode && buffer.position) buffer.position = char_prev(buffer.position, buffer.value);
		}

	#pragma endregion

	#pragma region "End Of Input"

		// El terminal se ha cerrado: se termina como con Ctrl+D en una línea vacía
		static void end_of_input() {
			if (hist_searching) {
				buffer.c = 7;
				history_search();
			}
			display_finish("");
			free(buffer.value);
			buffer.value = NULL;
		}

	#pragma endregion

	#pragma region "Without Terminal"

		// Modo interactivo sin terminal, como 42sh -i < fichero: igual que bash, el prompt va a
		// stderr sin los marcadores \001 y \002, y la línea se lee sin editor. Byte a byte,
		// para no quitar a las órdenes siguientes la entrada que les toca
		static char *read_plain_line(const char *prompt) {
			t_text	line = {0};
			char	c;
			ssize_t	readed;

			for (const char *p = prompt; p && *p; ++p) {
				if (*p != '\001' && *p != '\002') write(STDERR_FILENO, p, 1);
			}
			while (1) {
				// Con TMOUT, se espera como mucho hasta el plazo
				int timeout = key_deadline_remaining();
				struct pollfd input = { STDIN_FILENO, POLLIN, 0 };
				if (timeout >= 0 && poll(&input, 1, timeout) == 0) {
					text_free(&line);
					terminal.timed_out = 1;
					return (NULL);
				}

				readed = read(STDIN_FILENO, &c, 1);
				if (!readed) break;
				if (readed < 0 && errno == EINTR) continue;
				if (readed < 0 || c == '\n') break;
				text_append(&line, &c, 1);
			}
			if (!readed && !line.len) {
				terminal.input_closed = 1;
				return (NULL);
			}
			if (!line.value) return (ft_strdup(""));
			return (text_take(&line));
		}

	#pragma endregion

	#pragma region "ReadInput"

		char *readinput(char *prompt) {
			if (!isatty(STDIN_FILENO)) return (read_plain_line(prompt));
			int result = 0;
			buffer.size = 1024;
			buffer.position = buffer.length = vi_mode = 0;
			buffer.value = calloc(buffer.size, sizeof(char));
			buffer.CTRL = buffer.ALT = buffer.SHIFT = 0;
			buffer.mark = buffer.mark_set = 0;
			quote_next = 0;
			if (buffer.value && g_initial) {
				size_t initial_len = strlen(g_initial);
				if (initial_len + 1 >= buffer.size) {
					char *grown = realloc(buffer.value, initial_len + 1024);
					if (grown) {
						buffer.value = grown;
						buffer.size = initial_len + 1024;
					}
				}
				if (initial_len + 1 < buffer.size) {
					memcpy(buffer.value, g_initial, initial_len + 1);
					buffer.position = buffer.length = initial_len;
				}
			}

			enable_raw_mode();

			// Como bash, el pegado entre corchetes solo está activo mientras se edita
			paste_mode = (shell.options.emacs || shell.options.vi);
			if (paste_mode) display_paste_mode(1);
			if (shell.options.vi) undo_group_begin();

			free(term_prompt);
			term_prompt = ft_strdup(prompt);
			restart_line();

			while (!result) {
				// En emacs, ESC es el prefijo de Meta, salvo tras Ctrl+V
				t_key_status status = key_read(&buffer.key, shell.options.emacs && !quote_next);

				if (status == KEY_EOF || !isatty(STDIN_FILENO)) {
					terminal.input_closed = 1;
					end_of_input();
					break;
				}
				if (status == KEY_TIMEOUT) {
					terminal.timed_out = 1;
					end_of_input();
					break;
				}
				if (status == KEY_RESIZE) {
					display_resize();
					redisplay();
					continue;
				}
				if (status == KEY_CHILD) {
					notify_now();
					continue;
				}

				// Un SIGINT de fuera, como kill -INT, es lo mismo que Ctrl+C
				if (status == KEY_INTERRUPT) {
					quote_next = 0;
					buffer.key.bytes[0] = 3;
					buffer.key.len = 1;
				}

				if (buffer.key.paste || buffer.key.bytes[0] != '\t') autocomplete_forget();
				kill_ring_next_key();
				if (quote_next && !buffer.key.paste) {
					quote_next = 0;
					quoted_insert();
					redisplay();
					continue;
				}
				quote_next = 0;

				// Ctrl+Espacio da un NUL: solo emacs lo usa, para poner la marca
				if (!buffer.key.paste && !buffer.key.bytes[0] && (!shell.options.emacs || hist_searching)) continue;
				if (buffer.key.paste) {
					if (hist_searching) {
						buffer.c = 0;
						history_search();
					}
					insert_paste();
					redisplay();
					continue;
				}
				buffer.c = buffer.key.bytes[0];

				if (hist_searching && history_search()) {
					redisplay();
					continue;
				}

				if		(shell.options.emacs)	result = readline();
				else if	(shell.options.vi)		result = vi();
				else							result = dumb();

				if (result == 2) {
					result = 0;
					restart_line();
					continue;
				}
				if (!result) {
					redisplay();
					continue;
				}

				if (!plain_line && history_expansion()) result = 0;
			}

			history_set_pos_last();
			undo_clear();
			autocomplete_forget();

			disable_raw_mode();

			return (buffer.value);
		}

	#pragma endregion

	#pragma region "Read"

		// read -e: una línea con el editor, con el texto de -i ya escrito y sin expansión del
		// historial. Devuelve NULL con Ctrl+D en una línea vacía
		char *readinput_line(const char *prompt, const char *initial) {
			if (!isatty(STDIN_FILENO)) return (read_plain_line(prompt));

			plain_line = 1;
			if (initial && *initial) g_initial = ft_strdup(initial);
			char *line = readinput((char *)prompt);
			free(g_initial);
			g_initial = NULL;
			plain_line = 0;
			return (line);
		}

	#pragma endregion

	#pragma region "Free"

		// Libera lo que el editor conserva entre líneas: el portapapeles de vi, el pintado y la cola de teclas.
		// buffer.value no, porque es la línea devuelta y la libera quien la recibe
		void readinput_free(void) {
			undo_clear();
			autocomplete_forget();
			vi_free();
			kill_ring_free();
			display_free();
			key_free();
		}

	#pragma endregion

#pragma endregion
