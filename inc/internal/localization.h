#pragma once

#pragma region "Methods"

	// Variables de locale y traducción de $"..." (locale.c)
	int		locale_variable(const char *name);
	void	locale_variable_changed(const char *name);
	void	locale_quiet(int quiet);
	char	*locale_translate(const char *message);
	void	locale_dump(const char *message, int line);
	char	*locale_quote(const char *text, int in_double);

#pragma endregion
