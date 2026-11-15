#pragma once

#pragma region "Includes"

	#include "parser/lexer.h"
	#include "internal/descriptor.h"

#pragma endregion

#pragma region "Structures"

	// Una copia del destino de la traza, hecha antes de las redirecciones de la orden
	typedef struct s_xtrace_hold {
		int			fd;
		int			previous;
		t_fd_guard	guard;
	} t_xtrace_hold;

#pragma endregion

#pragma region "Methods"

	// set -x: cada orden por la salida de errores (o BASH_XTRACEFD) con PS4 delante
	int		xtrace_active(void);
	void	xtrace_words(int argc, char **argv);
	void	xtrace_assignment(const char *text, int compound);
	void	xtrace_declaration(int argc, char **argv);
	void	xtrace_text(const char *prefix, const char *text, const char *suffix);
	void	xtrace_owned(char *text);
	void	xtrace_append_word(t_text *out, const char *word);
	void	xtrace_fd_check(const char *value);
	void	xtrace_hold(t_xtrace_hold *hold);
	void	xtrace_release(t_xtrace_hold *hold);

	// En printf.c: $'...' como ansic_quote de bash
	void	ansic_quote(const char *text, t_text *out);
	char	*printable_name(const char *name);

#pragma endregion
