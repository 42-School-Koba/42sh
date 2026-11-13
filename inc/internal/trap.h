#pragma once

#pragma region "Includes"

	#include <signal.h>

#pragma endregion

#pragma region "Variables"

	#pragma region "Defines"

		// Las trampas que no son señales van detrás de ellas, en el orden de bash
		#define TRAP_EXIT		0
		#define TRAP_DEBUG		(NSIG)
		#define TRAP_ERR		(NSIG + 1)
		#define TRAP_RETURN		(NSIG + 2)
		#define TRAP_COUNT		(NSIG + 3)

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	int			trap_index(const char *name);
	const char	*trap_name(int index);
	const char	*trap_command(int index);
	void		trap_set(int index, const char *command);
	void		trap_print(int index);
	void		trap_handler(int sig);
	int			traps_pending(void);
	int			traps_run_pending(void);
	void		trap_run_exit(void);
	void		trap_run_err(void);
	void		trap_run_debug(void);
	void		trap_run_return(void);
	int			trap_running(void);
	int			trap_status(void);
	int			trap_is_set(int index);
	void		traps_child_reset(void);
	void		traps_clear(void);
	char		*trap_take(int index);
	void		trap_give(int index, char *command);

#pragma endregion
