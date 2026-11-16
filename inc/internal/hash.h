#pragma once

#pragma region "Variables"

	#pragma region "Structures"

		typedef struct s_hash {
			char			*name;
			char			*path;
			int				hits;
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
	void	hash_destroy(void);
	int		hash_exists();
	//	---------- PRINT -----------
	int		hash_print(char *name, int reusable, int print_name);

#pragma endregion
