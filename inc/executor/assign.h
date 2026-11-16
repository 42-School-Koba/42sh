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
			char				*temporary;		// el valor tras la asignación, para temporary_show
			t_var_type			temporary_flags;
			struct s_saved_var	*next;
		} t_saved_var;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	// Devuelven 0, 1 si una asignación falla o ASSIGN_EXPANSION si falla una expansión
	#define ASSIGN_EXPANSION	2
	// En flags de assign_text: el texto viene de un builtin (declare, read, printf -v) o de
	// {a[k]}>f, así que la clave de un asociativo se vuelve a expandir, como en bash, salvo con
	// assoc_expand_once. Una asignación de la línea ya la trae expandida
	#define ASSIGN_EXPAND_KEY	(1 << 20)
	// declare la expande también con assoc_expand_once, como bash
	#define ASSIGN_KEY_ALWAYS	(1 << 21)
	int		assign_permanent(const t_word *assigns);
	int		assign_special(const t_word *assigns, t_saved_var **saved_list);
	int		assign_text(const char *text, const char *builtin, int flags, int local, int compound);
	int		assign_text_at(const char *text, long equals, const char *builtin, int flags, int local, int compound);
	char	*assign_array_prepare(const char *name, const char *builtin, int clear);
	int		assign_array_element(const char *name, long index, const char *value);
	int		assign_temporary(const t_word *assigns, t_saved_var **saved_list);
	void	restore_temporary(t_saved_var **saved_list);
	void	temporary_hide(t_saved_var *saved_list);
	void	temporary_show(t_saved_var *saved_list);
	void	saved_free(t_saved_var *saved);

#pragma endregion
