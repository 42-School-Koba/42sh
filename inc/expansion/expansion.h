#pragma once

#pragma region "Includes"

	#include "internal/cleanup.h"
	#include "parser/ast.h"

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		// Origen de cada byte de un campo. Decide la división en palabras (solo lo expandido sin
		// comillas) y qué caracteres de un patrón están activos (todo lo que no va entre comillas)
		typedef enum e_mask {
			MASK_LITERAL,				// texto sin comillas escrito en la palabra
			MASK_EXPANDED,				// resultado de una expansión sin comillas
			MASK_QUOTED					// entre comillas, escapado o resultado de la tilde
		} t_mask;

		typedef enum e_expand_flags {
			EXPAND_DEFAULT		= 0,
			EXPAND_SPLIT		= 1 << 0,	// división en palabras con IFS
			EXPAND_SINGLE		= 1 << 1,	// un solo campo: "$@" se une con espacios y $* con IFS
			EXPAND_TILDE		= 1 << 2,	// tilde al principio de la palabra
			EXPAND_ASSIGN		= 1 << 3,	// tilde también detrás del primer = y de cada :
			EXPAND_BRACE		= 1 << 4	// expansión de llaves antes que nada
		} t_expand_flags;

	#pragma endregion

	#pragma region "Structures"

		// Un campo expandido. value y mask terminan en '\0' y tienen len bytes
		typedef struct s_field {
			char			*value;
			char			*mask;			// un t_mask por byte
			size_t			len;
			struct s_field	*next;
		} t_field;

		// Estado de la expansión de una palabra: los campos terminados y el que se está formando
		typedef struct s_expander {
			t_field			*head;
			t_field			**tail;
			t_text			value;
			t_text			mask;
			int				have;			// el campo en curso existe, aunque esté vacío ("" o "$a")
			int				after_white;	// lo último fue un separador blanco de IFS
			int				flags;			// EXPAND_*
			t_mask			literal;		// cómo cuenta el texto sin comillas: en ${u:-a b}, como expandido
			t_cleanup		cleanup;		// apuntado mientras vive: un hijo de una sustitución lo libera
		} t_expander;

		// Valor de un parámetro: un escalar o la lista de $@, $* o a[@]
		typedef struct s_value {
			char			**items;
			int				count;
			int				capacity;		// espacio reservado en items, sin contar el NULL final
			int				list;			// varios elementos: @, * o [@] y [*]
			int				star;			// $* o [*]: entre comillas se unen en un campo
			int				set;			// el parámetro existe
		} t_value;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	// Contextos (expand.c). Devuelven NULL si la expansión ha fallado, con el error avisado
	char	**expand_argv(const t_word *words, int *argc);
	char	*expand_string(const t_word *word);
	char	*expand_assignment(const t_word *word);
	char	*expand_assignment_at(const t_word *word, long *equals);
	char	*expand_compound(const t_word *word);
	char	*expand_target(const t_word *word, int *ambiguous);
	char	*expand_pattern(const t_word *word);
	char	*expand_regex(const t_word *word);
	char	*expand_heredoc(const char *body);
	int		expansion_status(void);

	// Motor (expand.c)
	void	expander_init(t_expander *exp, int flags);
	void	expansion_hold(t_cleanup *node, void (*release)(void *data), void *data);
	void	release_fields(void *data);
	void	release_parts(void *data);
	void	release_string(void *data);
	void	expander_free(t_expander *exp);
	void	expander_append(t_expander *exp, const char *value, size_t len, t_mask mask);
	void	expander_close(t_expander *exp);
	t_field	*expander_finish(t_expander *exp);
	int		expand_parts(t_expander *exp, const t_part *parts, int word_start);
	char	*expand_text(const char *text, size_t len, t_segment_mode mode, int tilde);
	char	*expand_text_pattern(const char *text, size_t len);
	t_field	*expand_text_field(const char *text, size_t len);
	t_field	*expand_text_split(const char *text, size_t len);
	char	*field_pattern(const t_field *field);
	void	field_free(t_field *field);
	void	expansion_discard(void);
	void	expansion_discard_assign(void);
	void	expansion_abort(int status);
	void	expansion_fatal(void);
	void	expansion_fatal_failure(void);

	// Parámetros (parameter.c y operator.c)
	int		parameter_expand(t_expander *exp, const t_part *part);
	int		parameter_is_set(const char *text, int reference, int expand_key);
	void	parameter_array_values(const char *name, t_value *value, int keys);
	void	value_free(t_value *value);
	void	value_add(t_value *value, const char *item);
	char	*value_join(const t_value *value, int star);
	int		parameter_operator(t_expander *exp, const t_part *part, t_value *value, const char *name, const char *subscript, const char *op);

	// Aritmética (arithmetic.c). Devuelven 1 si falla, con el error avisado
	int			arith_evaluate(const char *expression, const char *command, long *value);
	int			arith_evaluate_raw(const char *expression, const char *command, long *value);
	int			arith_expand(const char *text, size_t len, const char *command, long *value);
	int			arith_subscript(const char *subscript, long *value);
	int			arith_integer(const char *text, long *value);
	int			arith_integer_soft(const char *text, long *value);
	const char	*arith_context(const char *builtin);
	const char	*arith_running(void);
	void		arith_discard(void);
	void		arith_abandon(void);
	int			arith_status(void);

	// Transformaciones ${x@Q} y compañía (transform.c)
	char	*transform_quote(const char *value);
	char	*transform_escapes(const char *value);
	char	*transform_prompt(const char *value);
	char	*transform_case(const char *value, char operator);
	int		transform_apply(t_value *value, const char *name, const char *subscript, char operator);

	// Sustituciones de comandos y de procesos (substitution.c)
	char	*command_substitute(const char *text);
	int		command_substitutions(void);
	char	*process_substitute(const char *text, int output);
	int		process_mark(void);
	void	process_close(int mark);
	void	process_clear(void);

	// Llaves (brace.c). emit recibe cada palabra que sale, y devuelve distinto de 0 si falla
	typedef int (*t_brace_emit)(void *data, const t_part *parts);
	int		brace_expand(const t_part *parts, t_brace_emit emit, void *data);

	// Tilde (tilde.c)
	char	*tilde_value(const char *prefix, size_t len);

#pragma endregion
