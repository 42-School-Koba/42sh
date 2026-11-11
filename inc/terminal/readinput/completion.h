#pragma once

#pragma region "Includes"

	#include "parser/lexer.h"

	#include <stddef.h>

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		// Qué se completa en la palabra del cursor
		typedef enum e_complete_kind {
			COMPLETE_COMMAND,			// nombre de comando
			COMPLETE_FILE,				// cualquier fichero
			COMPLETE_EXECUTABLE,		// ejecutables y directorios: nombre de comando con /
			COMPLETE_DIRECTORY,			// solo directorios, como en cd
			COMPLETE_VARIABLE,			// detrás de $
			COMPLETE_BRACE,				// detrás de ${
			COMPLETE_USER,				// detrás de ~
			COMPLETE_VARIABLE_NAME,		// nombres de variables, como en unset
			COMPLETE_ALIAS,
			COMPLETE_BUILTIN,
			COMPLETE_SET_OPTION,		// detrás de set -o
			COMPLETE_SHOPT_OPTION,
			COMPLETE_BUILTIN_OPTION		// -X de la línea de sintaxis del builtin
		} t_complete_kind;

	#pragma endregion

	#pragma region "Structures"

		// La palabra que se completa. Se sustituye el buffer desde start hasta el cursor
		typedef struct s_completion {
			t_complete_kind	kind;
			size_t			start;
			char			*prefix;		// lo ya escrito desde start, sin comillas
			char			*directory;		// en ficheros, directorio expandido donde se busca, o NULL
			char			*command;		// comando de la orden, para los argumentos de los builtins
			t_quote			start_quote;	// comilla abierta en start
			t_quote			end_quote;		// comilla abierta en el cursor
			int				word_start;		// start es el principio de la palabra
			char			*glob;			// la palabra como patrón, si tiene comodines sin comillas
			size_t			glob_start;		// dónde empieza esa palabra
		} t_completion;

		typedef struct s_match {
			char			*name;
			int				directory;
		} t_match;

		typedef struct s_matches {
			t_match			*items;
			size_t			count;
			size_t			capacity;
		} t_matches;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	// Contexto
	int		completion_context(const char *line, size_t cursor, t_completion *completion);
	void	completion_free(t_completion *completion);

	// Opciones
	void	matches_collect(const t_completion *completion, t_matches *matches);
	void	matches_free(t_matches *matches);

#pragma endregion
