#pragma once

#pragma region "Variables"

	#pragma region "Structures"

		// AST temporal hasta la etapa 2 del plan: solo guarda el primer comando simple ya convertido
		// en argv, que es lo único que el shell sabe ejecutar por ahora
		typedef struct s_ast {
			int		argc;
			char	**argv;
		} t_ast;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	t_ast	*ast_create(void);
	void	ast_free(t_ast **ast);
	void	ast_print(const t_ast *ast);
	char	**get_argv_from_ast(const t_ast *ast, int *argc);

#pragma endregion
