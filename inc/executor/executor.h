#pragma once

#pragma region "Includes"

	#include "parser/ast.h"

	#include <sys/types.h>

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		// Cómo se busca un comando que no es una función ni un builtin
		typedef enum e_search_flags {
			SEARCH_DEFAULT			= 0,
			SEARCH_DEFAULT_PATH		= 1 << 0		// command -p: el PATH estándar del sistema
		} t_search_flags;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	// Ejecutor
	void	execute(const t_node *node);
	int		execute_simple(const t_node *node);
	int		execute_argv(int argc, char **argv, int flags);
	int		executor_ignoring_errors(void);
	int		executor_stopped(void);

	// Palabras (provisional hasta las expansiones de la etapa 6)
	char	*word_to_string(const t_word *word);
	char	**words_to_argv(const t_word *words, int *argc);
	char	*command_text(const t_node *simple);

	// Búsqueda de comandos
	char	*command_search(const char *name, int flags);
	char	*command_path(const char *name, const char *path_value);
	char	**command_path_all(const char *name, const char *path_value);
	char	*command_standard_path(void);

	// Procesos
	pid_t	spawn(void);
	int		wait_child(pid_t pid, const char *command);
	void	exec_file(const char *path, char **argv, char **envp);

#pragma endregion
