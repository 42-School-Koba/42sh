#pragma region "Includes"

	#include "internal/trap.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "terminal/terminal.h"
	#include "terminal/input.h"
	#include "utils/utils.h"

	#include <stdio.h>
	#include <string.h>
	#include <strings.h>
	#include <unistd.h>

#pragma endregion

#pragma region "Variables"

	// La orden de cada trampa: NULL es la acción por defecto y "" ignorar la señal
	static char						*g_traps[TRAP_COUNT];
	// Las señales atrapadas solo se marcan; la orden se ejecuta entre órdenes
	static volatile sig_atomic_t	g_pending[NSIG];
	static volatile sig_atomic_t	g_any_pending;
	// Dentro de una trampa no se ejecutan DEBUG, ERR ni RETURN
	static int						g_running;

#pragma endregion

#pragma region "Names"

	// EXIT, DEBUG, ERR, RETURN, un número o una señal, con o sin SIG y en cualquier caja, como
	// decode_signal de bash. Devuelve -1 si no es válido
	int trap_index(const char *name) {
		if (!name || !*name) return (-1);

		if (!strcasecmp(name, "EXIT"))		return (TRAP_EXIT);
		if (!strcasecmp(name, "DEBUG"))		return (TRAP_DEBUG);
		if (!strcasecmp(name, "ERR"))		return (TRAP_ERR);
		if (!strcasecmp(name, "RETURN"))	return (TRAP_RETURN);

		int digits = 1;
		for (const char *c = name; *c; ++c) digits &= (*c >= '0' && *c <= '9');
		if (digits) {
			long number = atol(name);
			if (strlen(name) > 3 || number >= NSIG) return (-1);
			return ((int)number);
		}

		int sig = str_to_signal(name);
		if (sig <= 0 || sig >= NSIG) return (-1);
		return (sig);
	}

	const char *trap_name(int index) {
		if (index == TRAP_EXIT)		return ("EXIT");
		if (index == TRAP_DEBUG)	return ("DEBUG");
		if (index == TRAP_ERR)		return ("ERR");
		if (index == TRAP_RETURN)	return ("RETURN");
		return (signal_to_str(index));
	}

	const char *trap_command(int index) {
		if (index < 0 || index >= TRAP_COUNT) return (NULL);
		return (g_traps[index]);
	}

#pragma endregion

#pragma region "Set"

	// En un shell no interactivo, una señal que ya venía ignorada no se puede atrapar ni
	// restaurar, como en POSIX: se acepta sin hacer nada
	void trap_set(int index, const char *command) {
		if (index < 0 || index >= TRAP_COUNT) return;

		int is_signal = (index > 0 && index < NSIG);
		if (is_signal && signal_ignored_at_start(index) && shell.mode != MD_INTERACTIVE) return;

		free(g_traps[index]);
		g_traps[index] = NULL;
		if (command) g_traps[index] = ft_strdup(command);
		if (is_signal) {
			g_pending[index] = 0;
			signal_install(index);
		}
	}

	// trap -- 'orden' NOMBRE, con las comillas simples de dentro como '\''
	void trap_print(int index) {
		const char *command = trap_command(index);
		if (!command) return;

		t_text out = {0};
		text_append(&out, "trap -- '", 9);
		for (const char *c = command; *c; ++c) {
			if (*c == '\'')	text_append(&out, "'\\''", 4);
			else			text_append_char(&out, *c);
		}
		text_append(&out, "' ", 2);
		const char *name = trap_name(index);
		if (name) text_append(&out, name, strlen(name));
		text_append_char(&out, '\n');

		// Con print, para que trap avise si no se puede escribir
		char *line = text_take(&out);
		if (line) print(STDOUT_FILENO, line, P_RESET_PRINT);
		free(line);
	}

#pragma endregion

#pragma region "Handler"

	void trap_handler(int sig) {
		if (sig <= 0 || sig >= NSIG) return;
		g_pending[sig] = 1;
		g_any_pending = 1;
	}

	int traps_pending(void) {
		return (g_any_pending);
	}

#pragma endregion

#pragma region "Run"

	#pragma region "Command"

		static void release_command(void *data) {
			char **command = data;

			free(*command);
			*command = NULL;
		}

		// Una copia, porque la trampa puede cambiarse a sí misma, que va en la pila de limpieza
		// por si un hijo sale en mitad de ella
		static void run_command(char *command) {
			t_cleanup cleanup;

			cleanup_push(&cleanup, release_command, &command);
			g_running++;
			run_string(command, SOURCE_EVAL);
			g_running--;
			cleanup_pop(&cleanup);
			free(command);
		}

		// Ejecuta la orden de una trampa. $? se conserva, salvo que la trampa llame a exit
		static void run_trap(int index) {
			if (!g_traps[index] || !*g_traps[index]) return;

			char *command = ft_strdup(g_traps[index]);
			if (!command) return;

			int exit_code = shell.exit_code;
			run_command(command);
			if (!shell.exit) shell.exit_code = exit_code;
		}

	#pragma endregion

	// Las señales atrapadas que han llegado, en orden. Devuelve la última, o 0
	int traps_run_pending(void) {
		int last = 0;

		while (g_any_pending) {
			g_any_pending = 0;
			for (int sig = 1; sig < NSIG; ++sig) {
				if (!g_pending[sig]) continue;
				g_pending[sig] = 0;
				last = sig;
				run_trap(sig);
			}
		}
		return (last);
	}

	// Al salir del shell, una sola vez. Su exit cambia el código; si no, se conserva
	void trap_run_exit(void) {
		char *command = g_traps[TRAP_EXIT];
		g_traps[TRAP_EXIT] = NULL;
		if (!command) return;
		if (!*command) {
			free(command);
			return;
		}

		int exit_code = shell.exit_code;
		shell.exit = 0;
		shell.discard = DISCARD_NONE;
		shell.interrupted = 0;
		run_command(command);
		if (!shell.exit) shell.exit_code = exit_code;
		shell.exit = 1;
	}

	void trap_run_err(void) {
		if (!g_running) run_trap(TRAP_ERR);
	}

	void trap_run_debug(void) {
		if (!g_running) run_trap(TRAP_DEBUG);
	}

	void trap_run_return(void) {
		if (!g_running) run_trap(TRAP_RETURN);
	}

	int trap_running(void) {
		return (g_running > 0);
	}

#pragma endregion

#pragma region "Functions"

	// Quita la orden de una trampa sin tocar las señales y la devuelve, para las que una función
	// no ve (DEBUG, RETURN y ERR). NULL si no había
	char *trap_take(int index) {
		char *command = g_traps[index];

		g_traps[index] = NULL;
		return (command);
	}

	// Devuelve lo que quitó trap_take, salvo que entretanto se haya puesto otra, como bash
	void trap_give(int index, char *command) {
		if (!command) return;
		if (g_traps[index])	free(command);
		else				g_traps[index] = command;
	}

#pragma endregion

#pragma region "Child"

	// Un subshell vuelve a la acción por defecto de las trampas que no ignoran la señal, como
	// bash. ERR sigue con set -E, y DEBUG y RETURN con set -T
	void traps_child_reset(void) {
		for (int index = 0; index < TRAP_COUNT; ++index) {
			if (!g_traps[index] || !*g_traps[index]) continue;
			if (index == TRAP_ERR && shell.options.errtrace) continue;
			if ((index == TRAP_DEBUG || index == TRAP_RETURN) && shell.options.functrace) continue;
			free(g_traps[index]);
			g_traps[index] = NULL;
		}
		for (int sig = 0; sig < NSIG; ++sig) g_pending[sig] = 0;
		g_any_pending = 0;
	}

	void traps_clear(void) {
		for (int index = 0; index < TRAP_COUNT; ++index) {
			free(g_traps[index]);
			g_traps[index] = NULL;
		}
	}

#pragma endregion
