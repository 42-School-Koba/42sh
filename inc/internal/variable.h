#pragma once

#pragma region "Includes"

	#include <stddef.h>

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		enum e_var_others {
			NO_REFERENCE		= 0,
			IS_REFERENCE		= 1
		};

		typedef enum e_var_type {
			VAR_NONE			= 0,
			VAR_EXPORTED		= 1 << 0,	// 0x01
			VAR_READONLY		= 1 << 1,	// 0x02
			VAR_INTEGER			= 1 << 2,	// 0x04
			VAR_ARRAY			= 1 << 3,	// 0x08
			VAR_ASSOCIATIVE		= 1 << 4, 	// 0x10
			VAR_REFERENCE		= 1 << 5,	// 0x20
			VAR_LOWER			= 1 << 6,	// declare -l: minúsculas al asignar
			VAR_UPPER			= 1 << 7,	// declare -u: mayúsculas al asignar
			VAR_TRACE			= 1 << 8,	// declare -t
			VAR_UNASSIGNED		= 1 << 9,	// array de declare -a o -A que no se ha asignado
			VAR_DYNAMIC			= 1 << 10,	// SECONDS, RANDOM...: el valor se calcula al leerla (dynamic.c)
			VAR_CAPITAL			= 1 << 11,	// declare -c: la primera letra en mayúscula y el resto en minúscula
			VAR_FRESH			= 1 << 12,	// dinámica que no se ha leído ni asignado: el listado la muestra sin valor
			VAR_NOASSIGN		= 1 << 13	// GROUPS: asignarla no hace nada, como noassign en bash
		} t_var_type;

		// Set:					var->flags |= VAR_EXPORTED
		// Set multiples:		var->flags |= (VAR_EXPORTED | VAR_READONLY)
		// Remove:				var->flags &= ~VAR_EXPORTED
		// Remove multiples:	var->flags &= ~(VAR_EXPORTED | VAR_READONLY);
		// Check:				if (var->flags & VAR_EXPORTED)
		// Check multiples:		if (var->flags & (VAR_EXPORTED | VAR_READONLY))
		// Check todos:			if ((var->flags & (VAR_EXPORTED | VAR_READONLY)) == (VAR_EXPORTED | VAR_READONLY))

	#pragma endregion

	#pragma region "Structures"

		typedef struct s_env t_env;
		typedef struct s_var t_var;
		typedef struct s_var {
			char			*key;		// Name of the variable
			union u_data {
					char	*scalar;	// For scalars
					t_var	**array;	// Elementos de un array: tabla hash de buckets cubetas que crece
				} data;
			t_var_type		flags;		// Type of the variable (exported, readonly, etc.)
			unsigned int	buckets;	// Cubetas de la tabla de un array
			unsigned int	count;		// Elementos de un array
			long			max_index;	// Índice mayor de un indexado: -1 sin elementos, -2 sin calcular
			t_var			*next;		// Pointer to the next variable in the slot of the hash table
		} t_var;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	//	---------- COMMON -----------
	t_var	*variable_get(t_env *env, const char *key, int reference);
	t_var	*variable_get_stored(t_env *env, const char *key, int reference);
	t_env	*variable_global_env(t_env *env);
	t_env	*variable_scope(t_env *env, const char *key);
	void	variable_env_link(t_env *env, t_env *parent);
	int		variable_validate(const char *key);
	int		variable_elements(const t_var *var, t_var ***elements);
	void	variable_array_replace(t_var *var, const char **values, int count);
	void	variable_assoc_replace(t_var *var, const char **keys, const char **values, int count, unsigned int buckets);
	int		variable_array_count(const t_var *var);
	long	variable_array_max_index(t_var *var);

	// Suma de índices que da la vuelta como en bash (arr[9223372036854775807]=x; ${arr[-1]}),
	// sin el comportamiento indefinido de desbordar un long
	static inline long	index_add(long a, long b) { return ((long)((unsigned long)a + (unsigned long)b)); }
	void	specials_set(t_env *env, const char *key, const char *value);
	void	specials_restore(t_env *popped);
		//	---------- SCALAR -----------
	char	*variable_scalar_get(t_env *env, const char *key);
	int		variable_scalar_set(t_env *env, const char *key, const char *value, int append, int type, int local);
	//	---------- ARRAY -----------
	char	*variable_array_get(t_env *env, const char *key, long index);
	int		variable_array_set(t_env *env, const char *key, long index, const char *value, int append, int local);
	int		variable_array_remove(t_env *env, const char *key, long index);
	int		variable_array_clear(t_env *env, const char *key);
	int		variable_array_convert(t_env *env, const char *key, int associative);
	char	*variable_array_values(t_env *env, const char *key);
	//	-------- ASSOCIATIVE -------
	char	*variable_assoc_get(t_env *env, const char *key, const char *assoc_key);
	int		variable_assoc_set(t_env *env, const char *key, const char *assoc_key, const char *value, int append, int local);
	int		variable_assoc_remove(t_env *env, const char *key, const char *assoc_key);
	char	*variable_assoc_values(t_env *env, const char *key);
	//	-------- REFERENCE ---------
	char	*variable_reference_get(t_env *env, const char *key);
	int		variable_reference_set(t_env *env, const char *key, const char *value, int append, int type, int local);
	int		variable_reference_del(t_env *env, const char *key);
	int		variable_array_reference(const char *text, char **name, char **subscript);
	int		variable_noassign(t_env *env, const char *key);
	char	*variable_reference_target(t_env *env, const char *name);
	t_var	*variable_reference_empty(t_env *env, const char *name);
	void	variable_attribute_letters(const t_var *var, char *letters);
	int		variable_reference_element(t_env *env, const char *name, char **base, char **subscript);
	//	---------- DELETE ----------
	int		variable_unset(t_env *env, const char *key, int reference);
	void	variable_make_unset(t_var *var);
	void	variable_clear_table(t_var **table);
	void	variable_invalid_add(const char *entry);
	void	variable_invalid_clear(void);
	void	variable_clear(t_env *env);
	//	---------- EXPORT ----------
	char	**variable_to_array(t_env *env);
	void	variable_print(t_env *env, unsigned int type, int sort, int local, int reuse);
	char	*variable_declaration(const t_var *var);
	//	-------- INITIALIZE --------
	int		variable_initialize(t_env *env, const char **envp);
	void	variable_from_array(t_env *env, const char **array);
	//	--------- DYNAMIC ----------
	void	dynamic_initialize(t_env *env);
	void	dynamic_import_options(int privileged);
	void	dynamic_refresh(t_var *var);
	void	dynamic_assigned(t_var *var);
	int		dynamic_assign(t_var *var, const char *value, int append, char **stored);
	void	dynamic_element_assigned(t_var *var, long index, const char *value);
	int		dynamic_assoc_assign(t_var *var, const char *key, const char *value, int append);
	void	dynamic_restored(t_var *var);

#pragma endregion
