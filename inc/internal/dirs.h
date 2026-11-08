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
	char	*dirs_rotate(int offset);
	int		dirs_push(char *path);
	char	*dirs_pop(int offset);
	void	dirs_clear();
	int		dirs_print(int offset, int line_mode, int no_tilde, int no_offset);
	int		dirs_length();

#pragma endregion


