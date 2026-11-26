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
			t_env				*scope;			// el ámbito de la variable tras la asignación
			struct s_saved_var	*next;
		} t_saved_var;

		// Lo que hace un export, readonly, declare -x o declare -r con una variable temporal
		// (temporary_propagate): la de un builtin se queda en el shell; la de una función, también,
		// y pasa a la temporal de la función de fuera que llamó, si la hay; la de eval o ., no
		typedef enum e_temporary_kind {
			TEMPORARY_BUILTIN,
			TEMPORARY_FUNCTION,
			TEMPORARY_SOURCE
		} t_temporary_kind;

		// Las asignaciones temporales de una orden que se ejecuta en el shell, mientras dura
		typedef struct s_temporary_frame {
			t_saved_var					**list;
			t_temporary_kind			kind;
			struct s_temporary_frame	*next;
		} t_temporary_frame;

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
	void	temporary_frame_push(t_temporary_frame *frame, t_saved_var **list, t_temporary_kind kind);
	void	temporary_frame_pop(t_temporary_frame *frame);
	void	temporary_propagate(const char *name);
	int		temporary_visible(const char *name);

#pragma endregion
