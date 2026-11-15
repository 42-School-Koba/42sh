#pragma once

#pragma region "Includes"

	#include <stddef.h>

#pragma endregion

#pragma region "Methods"

	//	---------- UTILS -----------
	size_t	char_size(unsigned char c);
	size_t	char_width(size_t position, const char *value);
	size_t	chars_width(size_t from, size_t to, const char *value);
	size_t	char_prev(size_t position, const char *value);
	size_t	nocolor_length(const char *str);
	char	*remove_colors(const char *str);
	//	-------- INITIALIZE --------
	void	terminal_update_limits();
	int		terminal_initialize();
	void	terminal_size_variables(int rows, int cols);
	int		terminal_size_check(int fd);
	void	terminal_size_announce(void);

#pragma endregion
