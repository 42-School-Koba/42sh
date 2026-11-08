#pragma region "Includes"

	#include "parser/lexer.h"

	#include <string.h>

#pragma endregion

#pragma region "Table"

	typedef struct s_operator {
		const char		*text;
		t_token_type	type;
	} t_operator;

	// Ordenada de mayor a menor longitud: gana siempre la coincidencia más larga
	static const t_operator g_operators[] = {
		{ "<<<",	TOKEN_TLESS },
		{ "<<-",	TOKEN_DLESSDASH },
		{ "&>>",	TOKEN_AND_DGREAT },
		{ ";;&",	TOKEN_DSEMI_AMP },
		{ "<<",		TOKEN_DLESS },
		{ ">>",		TOKEN_DGREAT },
		{ "<&",		TOKEN_LESSAND },
		{ ">&",		TOKEN_GREATAND },
		{ "<>",		TOKEN_LESSGREAT },
		{ ">|",		TOKEN_CLOBBER },
		{ "&&",		TOKEN_AND_IF },
		{ "||",		TOKEN_OR_IF },
		{ "|&",		TOKEN_PIPE_AMP },
		{ ";;",		TOKEN_DSEMI },
		{ ";&",		TOKEN_SEMI_AMP },
		{ "&>",		TOKEN_AND_GREAT },
		{ "<",		TOKEN_LESS },
		{ ">",		TOKEN_GREAT },
		{ "&",		TOKEN_AMP },
		{ "|",		TOKEN_PIPE },
		{ ";",		TOKEN_SEMI },
		{ "(",		TOKEN_LPAREN },
		{ ")",		TOKEN_RPAREN },
		{ "\n",		TOKEN_NEWLINE },
		{ NULL,		TOKEN_EOF },
	};

#pragma endregion

#pragma region "Metachar"

	// Caracteres que terminan una palabra sin comillas
	int lex_is_metachar(int c) {
		return (c == LEX_END || (c && strchr(" \t\n;&|()<>", c)));
	}

#pragma endregion

#pragma region "Operator"

	// Devuelve el operador que empieza en el cursor, o NULL si no hay ninguno.
	// <( y >( no son operadores: empiezan una palabra con sustitución de procesos
	t_token *lex_operator(t_lexer *lexer) {
		int c = lex_peek(lexer);
		if ((c == '<' || c == '>') && lex_peek_at(lexer, 1) == '(') return (NULL);

		for (int i = 0; g_operators[i].text; ++i) {
			const char	*text = g_operators[i].text;
			size_t		len = strlen(text);
			size_t		matched = 0;

			while (matched < len && lex_peek_at(lexer, matched) == (unsigned char)text[matched]) matched++;
			if (matched < len) continue;

			int line = lexer->line;
			for (size_t j = 0; j < len; ++j) {
				lex_peek(lexer);
				lex_advance(lexer);
			}
			return (token_new(lexer, g_operators[i].type, line));
		}

		return (NULL);
	}

#pragma endregion
