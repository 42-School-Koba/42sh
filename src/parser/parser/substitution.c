#pragma region "Includes"

	#include "parser/parser.h"

	#include <stdlib.h>

#pragma endregion

#pragma region "Body"

	// Lista de comandos hasta el ) que cierra la sustitución, que puede estar vacía: $( ).
	// El ) queda como token adelantado. El árbol solo sirve para encontrar el final
	static int substitution_body(t_parser *parser, t_node **body) {
		parser_skip_newlines(parser);
		if (parser_peek_type(parser) == TOKEN_RPAREN) return (1);

		*body = parse_compound_list(parser);
		if (!*body) return (parser_error(parser), 0);
		if (parser_peek_type(parser) != TOKEN_RPAREN) return (parser_error(parser), 0);

		return (1);
	}

#pragma endregion

#pragma region "Substitution"

	// $(...), <(...) y >(...), con la apertura ya consumida. El contenido se analiza como un
	// comando, que es lo único que resuelve un case dentro: $(case x in x) echo;; esac).
	// En out queda el texto de la entrada sin el ) final, para analizarlo otra vez al ejecutar
	static int substitution(t_lexer *lexer, t_text *out, int start_line) {
		t_parser *parser = lexer->parser;
		if (!parser) return (scan_command_body(lexer, out, start_line));

		t_lexer_context	saved;
		t_text			capture = {0};
		t_node			*body = NULL;
		t_token			*outer_token = parser->token;

		parser->token = NULL;
		parser->substitution++;
		lex_enter_substitution(lexer, &saved, &capture);

		int valid = substitution_body(parser, &body);
		int at_end = (!valid && !parser->error);

		token_free(parser->token);
		parser->token = outer_token;
		parser->substitution--;
		lex_leave_substitution(lexer, &saved);
		node_free(body);

		// Si el error es el final de la entrada, aún no se ha mostrado
		if (!valid) text_free(&capture);
		if (at_end)	return (lex_set_error(lexer, "unexpected EOF while looking for matching `)'", lex_eof_line(lexer)));
		if (!valid)	return (lex_set_error(lexer, "", start_line));

		if (capture.len && capture.value[capture.len - 1] == ')') capture.len--;
		text_append(out, capture.value, capture.len);
		text_free(&capture);
		return (0);
	}

	// Cada sustitución anidada es un nivel más, con el tope de LEX_MAX_DEPTH
	int parse_substitution(t_lexer *lexer, t_text *out, int start_line) {
		if (lex_depth_enter(lexer)) return (-1);

		int result = substitution(lexer, out, start_line);
		lex_depth_leave(lexer);
		return (result);
	}

#pragma endregion
