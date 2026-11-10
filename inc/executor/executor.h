#pragma once

#pragma region "Includes"

	#include "parser/ast.h"
	#include "internal/cleanup.h"
	#include "internal/descriptor.h"

	#include <sys/types.h>
	#include <sys/resource.h>
	#include <time.h>

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		// Cómo se busca un comando que no es una función ni un builtin
		typedef enum e_search_flags {
			SEARCH_DEFAULT			= 0,
			SEARCH_DEFAULT_PATH		= 1 << 0		// command -p: el PATH estándar del sistema
		} t_search_flags;

		// Cómo se aplican las redirecciones con una lista para deshacerlas
		typedef enum e_redirect_flags {
			REDIRECT_DEFAULT		= 0,
			REDIRECT_NULL_COMMAND	= 1 << 0		// sin comando: {var} no se asigna y se cierra al terminar
		} t_redirect_flags;

	#pragma endregion

	#pragma region "Structures"

		// Estado de un descriptor antes de una redirección, para restaurarlo
		typedef struct s_saved_fd {
			int					fd;
			int					saved;			// copia a partir del 10, o -1 si estaba cerrado
			t_fd_guard			guard;
			struct s_saved_fd	*next;
		} t_saved_fd;

		// Un hijo que se espera: el de un comando externo, cada comando de un pipeline o un
		// subshell. node o text dan la orden para los mensajes de una muerte por señal
		typedef struct s_child {
			pid_t				pid;
			int					status;			// el de waitpid
			const t_node		*node;
			const char			*text;			// si no hay nodo
		} t_child;

		// Lo que hay que deshacer al terminar un builtin, un compuesto o una orden sin comando
		typedef struct s_redirections {
			t_saved_fd			*saved;			// el último guardado primero
			int					flags;			// REDIRECT_*
			t_cleanup			cleanup;
		} t_redirections;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	// Ejecutor
	void	execute(const t_node *node);
	int		execute_simple(const t_node *node);
	void	execute_simple_in_place(const t_node *node) __attribute__((noreturn));
	int		execute_argv(int argc, char **argv, int flags);
	int		executor_ignoring_errors(void);
	int		executor_stopped(void);

	// Pipelines, subshells y segundo plano
	int		pipeline_run(const t_node *node);
	void	execute_subshell(const t_node *node);
	void	execute_background(const t_node *node);
	void	execute_in_child(const t_node *node, int async) __attribute__((noreturn));
	void	pipestatus_set(const int *codes, int count);

	// Procesos en segundo plano, para $! y wait
	void	background_add(pid_t pid, const t_node *node);
	void	background_reap(void);
	int		background_wait(pid_t pid, int *found);
	int		background_wait_any(const pid_t *pids, int count, pid_t *finished);
	void	background_wait_all(void);
	int		background_running(void);
	void	background_clear(void);

	// time
	void	time_report(const struct timespec *start, const struct rusage *self, const struct rusage *children, int posix);
	void	time_start(struct timespec *start, struct rusage *self, struct rusage *children);

	// Palabras (provisional hasta las expansiones de la etapa 6)
	char	*word_to_string(const t_word *word);
	char	**words_to_argv(const t_word *words, int *argc);
	char	*command_text(const t_node *simple);
	char	*node_text(const t_node *node);
	char	*word_to_target(const t_word *word, int *ambiguous);

	// Redirecciones
	void	redirect_begin(t_redirections *undo, int flags);
	int		redirect_apply(const t_redir *redirs, t_redirections *undo);
	void	redirect_restore(t_redirections *undo);
	void	redirect_keep(t_redirections *undo);

	// Búsqueda de comandos
	char	*command_search(const char *name, int flags);
	char	*command_path(const char *name, const char *path_value);
	char	**command_path_all(const char *name, const char *path_value);
	char	*command_standard_path(void);

	// Procesos
	pid_t	spawn(void);
	void	subshell_enter(void);
	void	signals_default(void);
	int		wait_child(pid_t pid, const char *command);
	int		wait_status(pid_t pid, int *status);
	int		status_code(int status);
	void	signal_report(const t_child *children, int count, int deciding);
	int		exec_replace(const char *path, char **argv, char **envp);
	void	exec_file(const char *path, char **argv, char **envp);
	void	child_exit(int exit_code) __attribute__((noreturn));

#pragma endregion
