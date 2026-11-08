#pragma once

#pragma region "Includes"

	#include "parser/ast.h"
	#include "parser/lexer.h"

#pragma endregion

#pragma region "Methods"

	t_ast	*parse(char *input, t_read_line read_line, int interactive, const char *filename, int line);
	int		parse_dump_tokens(char *input, t_read_line read_line, int interactive, const char *filename, int line);
	void	syntax_error_print(const char *filename, const char *message, int line);

#pragma endregion
