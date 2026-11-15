#pragma once

#pragma region "Variables"

	#pragma region "Structures"

		typedef struct e_dir_stack {
			char				*path;
			struct e_dir_stack	*prev;
			struct e_dir_stack	*next;
		} t_dir_stack;

		typedef struct e_dirs {
			char			*cwd;
			t_dir_stack		*stack;
		} t_dirs;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	int		dirs_add(char *path);
	const char	*dirs_get(int index);
	void	dirs_set(int index, char *path);
	char	*dirs_take(int index);
	void	dirs_add_bottom(char *path);
	void	dirs_assign_element(long index, const char *value);
	void	dirs_clear();
	void	dirs_print(int index_flag, int desired, int vflag, int longform);
	int		dirs_length();
	int		dirs_legal_number(const char *text, long *number);

#pragma endregion


