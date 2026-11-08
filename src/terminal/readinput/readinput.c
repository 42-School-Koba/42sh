#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "terminal/readinput/display.h"
	#include "terminal/readinput/history.h"
	#include "terminal/readinput/prompt.h"
	#include "terminal/readinput/readinput.h"
	#include "terminal/readinput/termcaps.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

#pragma endregion

#pragma region "Variables"

	t_buffer	buffer;
	char		*term_prompt;
	int			raw_mode;
	int			vi_mode;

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
			raw.c_oflag &= ~(OPOST);									//	Disable post-processing of output (OPOST)
			raw.c_cc[VMIN] = 1;											//	Read at least 1 character before returning
			raw.c_cc[VTIME] = 0;										//	No timeout for read

			tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
		}

	#pragma endregion

	#pragma region "Disable"

		void disable_raw_mode() {
			if (raw_mode) {
				raw_mode = 0;
				display_flush();
				tcsetattr(STDIN_FILENO, TCSAFLUSH, &terminal.term);
				free(term_prompt); term_prompt = NULL;
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "ReadInput"

	#pragma region "Redisplay"

		// Tras cada tecla se pinta lo que haya cambiado: la búsqueda con Ctrl+R o la línea
		static void redisplay() {
			if (hist_searching)	history_search_redisplay();
			else				display_refresh();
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

	#pragma region "ReadInput"

		char *readinput(char *prompt) {
			if (!isatty(STDIN_FILENO)) return (NULL);
			int result = 0;
			buffer.size = 1024;
			buffer.position = buffer.length = vi_mode = 0;
			buffer.value = calloc(buffer.size, sizeof(char));
			buffer.CTRL = buffer.ALT = buffer.SHIFT = 0;

			enable_raw_mode();

			free(term_prompt);
			term_prompt = ft_strdup(prompt);
			restart_line();

			while (!result) {
				int readed = read(STDIN_FILENO, &buffer.c, 1);

				if (readed < 0) {
					if (shell.error == EINTR) {
						if (shell.exit) {
							display_finish("");
							disable_raw_mode();
							if (buffer.value) free(buffer.value);
							buffer.value = NULL;
							return (NULL);
						}
						continue;
					}
					return (NULL);
				}

				if (!isatty(STDIN_FILENO)) return (NULL);

				if (hist_searching && history_search()) {
					redisplay();
					continue;
				}

				if		(shell.options.emacs)	result = readline(readed);
				else if	(shell.options.vi)		result = vi();
				else							result = dumb(readed);

				if (result == 2) {
					result = 0;
					restart_line();
					continue;
				}
				if (!result) {
					redisplay();
					continue;
				}

				if (history_expansion()) result = 0;
			}

			history_set_pos_last();
			undo_clear();

			disable_raw_mode();

			return (buffer.value);
		}

	#pragma endregion

#pragma endregion
