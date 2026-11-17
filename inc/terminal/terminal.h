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

			char			*prompt;

			int				signal;
			int				input_closed;		// el terminal se ha cerrado: Ctrl+D no se puede ignorar
			int				timed_out;			// ha vencido TMOUT esperando una orden

			// Las señales solo marcan estas variables. El editor las atiende entre tecla y tecla
			volatile sig_atomic_t	pending_interrupt;
			volatile sig_atomic_t	pending_resize;
			volatile sig_atomic_t	pending_hangup;		// SIGHUP: el shell interactivo termina
			volatile sig_atomic_t	pending_child;		// SIGCHLD: con set -b se avisa en el acto
		} t_terminal;

	#pragma endregion

	extern t_terminal terminal;

#pragma endregion

#pragma region Methods

	const char	*signal_to_str(int sig);
	const char	*signal_description(int sig);
	int			str_to_signal(const char *sig);
	void		signals_set(void);
	void		signal_install(int sig);
	void		signals_default(int replace);
	void		signals_reset_pending(void);
	int			signal_ignored_at_start(int sig);
	int			signal_hard_ignored(int sig);
	void		signal_forget_ignored(int sig);
	void		signal_async_ignore(void);
	void		signal_async_forget(int sig);
	void		signal_wake(void);
	int			signal_wake_fd(void);
	void		signal_wake_drain(void);
	void		signal_list(int fd);
	void		shell_die_by_signal(int sig);
	void		shell_hangup(void) __attribute__((noreturn));
	int			no_interactive_input(char *value);
	int			interactive_input(void);
	void		ignoreeof_variable_changed(const char *name);
	void		ignoreeof_option(int value);
	void		ignoreeof_import(const char **envp);

#pragma endregion
