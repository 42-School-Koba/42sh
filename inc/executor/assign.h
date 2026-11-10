#pragma once

#pragma region "Includes"

	#include "parser/ast.h"
	#include "internal/variable.h"

#pragma endregion

#pragma region "Variables"

	#pragma region "Structures"

		// Una asignación separada en sus partes. Apunta dentro del texto de la palabra
		typedef struct s_assignment {
			char				*name;
			char				*subscript;		// lo de dentro de [ ], o NULL
			char				*value;
			int					append;			// +=
		} t_assignment;

		// Lo que había en una variable antes de una asignación temporal
		typedef struct s_saved_var {
			char				*name;
			int					existed;
			char				*value;
			t_var_type			flags;
			struct s_saved_var	*next;
		} t_saved_var;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	int		assign_permanent(const t_word *assigns);
	int		assign_temporary(const t_word *assigns, t_saved_var **saved_list);
	void	restore_temporary(t_saved_var **saved_list);
	void	saved_free(t_saved_var *saved);

#pragma endregion
