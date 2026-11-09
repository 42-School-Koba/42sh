#pragma once

#pragma region Includes

	#include <signal.h>
	#include <stddef.h>
	#include <termios.h>

#pragma endregion

#pragma region Variables

	#pragma region Structures

		typedef struct s_terminal {
			struct termios	term;
			size_t			rows;
			size_t			cols;
			char			*input;

			char 			*PS1;
			char 			*PS2;
			char 			*PS3;
			char 			*PS4;
			char			*prompt;

			int				bk_stdin;
			int				bk_stdout;
			int				bk_stderr;

			int				signal;
			int				input_closed;		// el terminal se ha cerrado: Ctrl+D no se puede ignorar

			// Las señales solo marcan estas variables. El editor las atiende entre tecla y tecla
			volatile sig_atomic_t	pending_interrupt;
			volatile sig_atomic_t	pending_resize;
		} t_terminal;

	#pragma endregion

	extern t_terminal terminal;

#pragma endregion

#pragma region Methods

	const char	*signal_to_str(int sig);
	int			str_to_signal(const char *sig);
	void		signals_set();
	int			no_interactive_input(char *value);
	int			interactive_input(void);

#pragma endregion
