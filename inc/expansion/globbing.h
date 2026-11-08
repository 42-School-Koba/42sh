#pragma once

#pragma region "Variables"

	#pragma region "Structures"

		typedef struct s_arg		t_arg;
		typedef struct s_pattern	t_pattern;
		typedef struct s_pattern {
			char 		*value;
			int			is_dir;
			t_pattern	*next;
		}	t_pattern;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	//	--------- GLOBBING ---------
	void		globbing(t_arg *args);

	//	--------- PATTERN ----------
	t_pattern	*pattern_create(char *pattern);
	void		pattern_clear(t_pattern **patterns);

	//	---------- MATCH -----------
	int			match_pattern(char *input, char *pattern);
	t_arg		*match_dir(t_pattern *pattern, char *basedir, char *dir);

	//	--------- BRACKETS ---------
	int			brackets(char * input, char *pattern, int i, int *j);

#pragma endregion
