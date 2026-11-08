#pragma region "Includes"

	#include "parser/ast.h"
	#include "parser/lexer.h"
	#include "utils/utils.h"

	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Create"

	t_ast *ast_create(void) {
		t_ast *ast = lex_alloc(sizeof(t_ast));
		ast->argc = 0;
		ast->argv = lex_alloc(sizeof(char *));
		ast->argv[0] = NULL;

		return (ast);
	}

#pragma endregion

#pragma region "Free"

	void ast_free(t_ast **ast) {
		if (!ast || !*ast) return;

		array_free((*ast)->argv);
		free(*ast);
		*ast = NULL;
	}

#pragma endregion

#pragma region "Print"

	// Volcado de depuración, con SH42_DEBUG_AST
	void ast_print(const t_ast *ast) {
		if (!ast) return;

		printf("COMMAND\n");
		for (int i = 0; i < ast->argc; ++i) printf("  argv[%d] = %s\n", i, ast->argv[i]);
	}

#pragma endregion

#pragma region "Argv"

	// Devuelve una copia del argv, que el llamador libera con array_free
	char **get_argv_from_ast(const t_ast *ast, int *argc) {
		*argc = 0;
		if (!ast) return (NULL);

		char **argv = lex_alloc((ast->argc + 1) * sizeof(char *));
		for (int i = 0; i < ast->argc; ++i) argv[i] = lex_strdup(ast->argv[i]);
		argv[ast->argc] = NULL;

		*argc = ast->argc;
		return (argv);
	}

#pragma endregion
