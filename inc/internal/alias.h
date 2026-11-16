#pragma once

#pragma region "Includes"

	#include <stddef.h>

#pragma endregion

#pragma region "Variables"

	#pragma region "Structures"

		typedef struct s_alias {
			char			*name;
			char			*value;
			long			order;		// cuándo se creó: BASH_ALIASES sale en ese orden, como en bash
			struct s_alias	*next;
		}	t_alias;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	//	---------- IMPORT ----------
	int		alias_add(const char *key, const char *value);
	int		alias_validate(const char *key);
	//	---------- EXPORT ----------
	t_alias	*alias_get(const char *key);
	char	*alias_get_value(const char *key);
	int		alias_print(void);
	int		alias_print_one(const t_alias *alias);
	//	---------- DELETE ----------
	int		alias_delete(const char *key);
	void	alias_clear();

#pragma endregion
