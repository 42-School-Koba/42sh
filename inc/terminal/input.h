#pragma once

#pragma region "Includes"

	#include "parser/parser.h"

#pragma endregion

#pragma region "Methods"

	// Puntos de entrada de todo lo que se lee y se ejecuta, en src/terminal/input.c
	int		run_string(const char *text, t_input_source source);
	t_node	*parse_only_command(const char *text);
	int		run_file(const char *path, t_input_source source);
	int		run_sourced(const char *path);
	t_node	*parse_first_command(const char *text, const char *name, int first_line);

#pragma endregion
