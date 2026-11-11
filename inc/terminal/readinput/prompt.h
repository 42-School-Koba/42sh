#pragma once

#pragma region "Variables"

	#pragma region "Enumerators"

		enum e_prompt_type {
			PS1,
			PS2,
			BOTH
		};

	#pragma endregion

	extern char	*prompt_PS1;
	extern char	*prompt_PS2;

#pragma endregion

#pragma region "Methods"

	//	---------- PROMPT ----------
	char	*prompt_decode(const char *text, int editing);
	char	*prompt_string(const char *value, int editing);
	char	*prompt_expand(const char *name, int editing);
	void	prompt_update(int type);
	void	prompt_clear(int type);
	int		prompt_initialize();

#pragma endregion
