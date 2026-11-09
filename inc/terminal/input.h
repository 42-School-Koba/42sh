#pragma once

#pragma region "Includes"

	#include "parser/parser.h"

#pragma endregion

#pragma region "Methods"

	// Puntos de entrada de todo lo que se lee y se ejecuta, en src/terminal/input.c
	int		run_string(const char *text, t_input_source source);
	int		run_file(const char *path, t_input_source source);

#pragma endregion
