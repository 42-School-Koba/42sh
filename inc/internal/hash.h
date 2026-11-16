#pragma once

#pragma region "Variables"

	#pragma region "Structures"

		typedef struct s_hash {
			char			*name;
			char			*path;
			int				hits;
			long			order;		// cuándo se creó: BASH_CMDS sale en ese orden, como en bash
			struct s_hash	*next;
		} t_hash;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	//	----------- GET ------------
	t_hash	*hash_find(const char *name, int no_hit);
	char	*hash_get(const char *name, int no_hit);
	//	----------- ADD ------------
	int		hash_add_path(const char *name, const char *path);
	int		hash_add(const char *path);
	//	---------- DELETE ----------
	int		hash_delete(const char *name);
	void	hash_clear();
	int		hash_exists();
	//	---------- PRINT -----------
	int		hash_print(char *name, int reusable, int print_name);

#pragma endregion
