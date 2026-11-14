#pragma once

#pragma region "Includes"

	#include "parser/ast.h"
	#include "parser/lexer.h"

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		// De dónde viene la entrada. Decide el formato de los mensajes de error
		typedef enum e_input_source {
			SOURCE_INTERACTIVE,			// 42sh: mensaje
			SOURCE_ARGUMENT,			// 42sh: -c: line N: mensaje
			SOURCE_FILE,				// script: line N: mensaje
			SOURCE_STDIN,				// 42sh: line N: mensaje
			SOURCE_EVAL,				// 42sh: eval: line N: mensaje
			SOURCE_SUBSTITUTION			// script: command substitution: line N: mensaje
		} t_input_source;

		typedef enum e_parse_status {
			PARSE_OK,					// hay una orden, o una línea vacía si el nodo es NULL
			PARSE_EOF,					// no queda entrada
			PARSE_ERROR					// error de sintaxis, ya mostrado
		} t_parse_status;

	#pragma endregion

	#pragma region "Structures"

		typedef struct s_parser {
			t_lexer			lexer;
			t_token			*token;				// token adelantado, o NULL si aún no se ha leído
			t_input_source	source;
			const char		*filename;
			int				error;
			int				substitution;		// profundidad de $(...) que se está analizando
			t_node			*current;			// orden que se está ejecutando
			struct s_parser	*outer;				// parser que estaba activo antes, como en un eval
		} t_parser;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	// Parser
	void			parser_init(t_parser *parser, char *first_line, t_read_line read_line, void *context, t_input_source source, const char *filename);
	t_parse_status	parser_next(t_parser *parser, t_node **node);
	int				parser_has_input(const t_parser *parser);
	void			parser_free(t_parser *parser);
	void			parser_free_all(void);
	int				parser_dump_tokens(t_parser *parser);
	void			parser_runtime_prefix(char *out, size_t size);
	void			parser_runtime_name(char *out, size_t size);
	const t_parser	*parser_active(void);
	const char		*parser_source_name(void);

	// Tokens
	t_token			*parser_peek(t_parser *parser);
	t_token_type	parser_peek_type(t_parser *parser);
	t_token			*parser_take(t_parser *parser);
	void			parser_skip(t_parser *parser);
	void			parser_skip_newlines(t_parser *parser);
	void			*parser_error(t_parser *parser);
	void			parser_message(t_parser *parser, const char *message, int line, int show_line);
	void			*parser_fail(t_parser *parser);
	char			*parser_near_text(const t_parser *parser);

	// Gramática
	int				starts_command(t_token_type type);
	t_node			*parse_list(t_parser *parser);
	t_node			*parse_compound_list(t_parser *parser);
	t_node			*parse_and_or(t_parser *parser);
	t_node			*parse_pipeline(t_parser *parser);
	t_node			*parse_command(t_parser *parser);
	t_node			*parse_simple_command(t_parser *parser);
	t_node			*parse_simple_command_from(t_parser *parser, t_token *first);
	t_node			*parse_conditional(t_parser *parser);
	t_node			*parse_coproc(t_parser *parser);
	int				parse_redirections(t_parser *parser, t_redir **redirs);

	// Compuestos
	int				starts_compound(t_token_type type);
	t_node			*parse_compound_command(t_parser *parser);
	t_node			*parse_grouping(t_parser *parser, t_node_type type, t_token_type close, int opened);

#pragma endregion
