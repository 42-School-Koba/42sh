#pragma once

#pragma region "Includes"

	#include "parser/ast.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"

#pragma endregion

#pragma region "Variables"

	// Las trampas que una función no ve salvo con set -T (DEBUG y RETURN) o set -E (ERR)
	#define CALL_HIDDEN_TRAPS	3

	#pragma region "Structures"

		// Una función definida. El cuerpo es una copia del compuesto, independiente del AST de la
		// orden que la definió. Si se redefine o se borra mientras se ejecuta, sale de la tabla
		// pero vive hasta que termina su última llamada
		typedef struct s_function {
			char				*name;
			t_node				*body;
			char				*source;		// fichero donde se definió, para los errores y BASH_SOURCE
			int					line;
			int					exported;		// export -f
			int					readonly;		// readonly -f: no se puede redefinir ni borrar
			int					calls;			// llamadas en curso
			int					removed;		// ya no está en la tabla
			struct s_function	*next;
		} t_function;

		// Una llamada en curso. Vive en la pila de C de quien llama
		// Una llamada a una función, o un fichero leído con . (function NULL y source su ruta)
		typedef struct s_call {
			t_function			*function;
			const char			*source;		// el fichero de un .
			const char			*command;		// . o source, como se llamó
			const void			*parser;		// parser activo al llamar: los mensajes son de la función hasta otro
			int					line;			// línea de la llamada (BASH_LINENO)
			int					loop_level;		// bucles de quien llama: break no los ve
			t_env				*env;
			char				*hidden[CALL_HIDDEN_TRAPS];
			int					*saved_options;	// local -: las opciones de set al hacerlo, por índice
			char				**args;			// lo que añade a BASH_ARGV, o NULL
			int					args_count;		// lo que añade a BASH_ARGC
			t_cleanup			cleanup;
			struct s_call		*outer;
		} t_call;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	// Tabla
	t_function	*function_find(const char *name);
	int			function_define(const char *name, const t_node *body, int line);
	int			function_unset(const char *name);
	t_function	**functions_sorted(int *count);
	const char	*function_flags(const t_function *function);
	void		function_print(const t_function *function, int definition);
	void		functions_clear(void);

	// Entorno: export -f
	char		**functions_environment(char **envp);
	void		functions_import(const char **envp, int privileged);

	// Llamadas
	int			function_call(t_function *function, int argc, char **argv);
	int			function_nest_limit(void);
	int			executor_stack_exhausted(void);
	unsigned	executor_stack_trips(void);
	size_t		executor_stack_left(void);
	const void	*function_call_parser(void);
	const char	*function_call_source(void);
	int			function_save_options(void);

	// FUNCNAME, BASH_SOURCE, BASH_LINENO, BASH_ARGV y BASH_ARGC
	void		function_args_init(void);
	void		function_args_clear(void);
	int			function_stack_variable(const char *key);
	int			function_stack_flags(const char *key);
	void		function_stack_set_flags(const char *key, int set, int unset);
	int			function_stack_unset(const char *key);
	char		*function_stack_get(const char *key, int index);
	char		*function_stack_declaration(const char *key);
	char		*function_stack_listing(const char *key, int reuse, int type);
	void		function_source_push(t_call *call, const char *path);
	void		function_source_pop(t_call *call);
	int			function_stack_count(const char *key);

#pragma endregion
