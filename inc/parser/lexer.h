#pragma once

#pragma region "Includes"

	#include <stddef.h>
	#include <stdio.h>

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		typedef enum e_token_type {
			TOKEN_WORD,
			TOKEN_IO_NUMBER,			// 2 en 2>f
			TOKEN_IO_VARNAME,			// {fd} en {fd}>f
			TOKEN_ARITH_COMMAND,		// (( expresión ))

			// Operadores de control
			TOKEN_NEWLINE,				// \n
			TOKEN_SEMI,					// ;
			TOKEN_AMP,					// &
			TOKEN_AND_IF,				// &&
			TOKEN_OR_IF,				// ||
			TOKEN_PIPE,					// |
			TOKEN_PIPE_AMP,				// |&
			TOKEN_DSEMI,				// ;;
			TOKEN_SEMI_AMP,				// ;&
			TOKEN_DSEMI_AMP,			// ;;&
			TOKEN_LPAREN,				// (
			TOKEN_RPAREN,				// )

			// Redirecciones
			TOKEN_LESS,					// <
			TOKEN_GREAT,				// >
			TOKEN_DGREAT,				// >>
			TOKEN_CLOBBER,				// >|
			TOKEN_LESSGREAT,			// <>
			TOKEN_DLESS,				// <<
			TOKEN_DLESSDASH,			// <<-
			TOKEN_TLESS,				// <<<
			TOKEN_LESSAND,				// <&
			TOKEN_GREATAND,				// >&
			TOKEN_AND_GREAT,			// &>
			TOKEN_AND_DGREAT,			// &>>

			// Palabras reservadas
			TOKEN_IF,
			TOKEN_THEN,
			TOKEN_ELSE,
			TOKEN_ELIF,
			TOKEN_FI,
			TOKEN_DO,
			TOKEN_DONE,
			TOKEN_CASE,
			TOKEN_ESAC,
			TOKEN_WHILE,
			TOKEN_UNTIL,
			TOKEN_FOR,
			TOKEN_SELECT,
			TOKEN_IN,
			TOKEN_FUNCTION,
			TOKEN_TIME,
			TOKEN_COPROC,
			TOKEN_LBRACE,				// {
			TOKEN_RBRACE,				// }
			TOKEN_BANG,					// !
			TOKEN_DLBRACKET,			// [[
			TOKEN_DRBRACKET,			// ]]

			TOKEN_EOF,
			TOKEN_ERROR
		} t_token_type;

		typedef enum e_part_type {
			PART_LITERAL,				// texto
			PART_PARAMETER,				// $nombre, $1, $?...
			PART_BRACE,					// ${...}
			PART_COMMAND,				// $(...)
			PART_BACKTICK,				// `...`
			PART_ARITHMETIC,			// $((...)) y $[...]
			PART_PROCESS_IN,			// <(...)
			PART_PROCESS_OUT			// >(...)
		} t_part_type;

		// Entrecomillado de un segmento. Lo necesitan la división en palabras y los patrones
		typedef enum e_quote {
			QUOTE_NONE,					// sin comillas
			QUOTE_DOUBLE,				// dentro de "..." o $"..."
			QUOTE_SINGLE				// '...', $'...' o escapado con \.
		} t_quote;

		enum e_token_flag {
			TOKEN_FLAG_QUOTED		= 1 << 0,	// la palabra lleva comillas o \ en algún punto
			TOKEN_FLAG_ASSIGNMENT	= 1 << 1,	// nombre=valor en posición de asignación
		};

	#pragma endregion

	#pragma region "Structures"

		typedef struct s_text {
			char			*value;
			size_t			len;
			size_t			capacity;
		} t_text;

		// Un segmento de una palabra. El texto de una expansión es su contenido sin delimitadores:
		// "x" para $x, "cmd" para $(cmd) y "1+2" para $((1+2))
		typedef struct s_part {
			t_part_type		type;
			t_quote			quote;
			char			*value;
			size_t			len;
			struct s_part	*next;
		} t_part;

		typedef struct s_token {
			t_token_type	type;
			int				flags;
			char			*text;				// texto original, o el mensaje en TOKEN_ERROR
			t_part			*parts;				// solo en TOKEN_WORD
			int				line;
		} t_token;

		// Texto pendiente de leer. Delante va el texto de los alias que se están expandiendo
		// y detrás las líneas de la entrada
		typedef struct s_input {
			char			*value;
			size_t			len;
			size_t			position;
			char			*alias;				// nombre del alias expandido, o NULL si es entrada
			int				alias_blank;		// el valor del alias acaba en blanco
			int				replay;				// texto devuelto por lex_unread
			struct s_input	*next;
		} t_input;

		// Devuelve la siguiente línea de la entrada con su '\n', o NULL al final
		typedef char *(*t_read_line)(void *context);

		typedef struct s_lexer {
			t_input			*input;
			t_read_line		read_line;
			void			*context;			// se pasa a read_line
			int				source_end;			// read_line ya ha devuelto NULL
			int				interactive;
			int				line;				// línea del siguiente carácter de la entrada
			int				ends_in_newline;	// el último carácter leído de la entrada es '\n'
			int				input_read;			// se ha leído algo de la entrada
			int				virtual_newline;	// ya se ha dado el salto de línea que falta al final
			t_text			record;				// texto original del token en curso
			t_text			line_text;			// línea física de la entrada que se está leyendo, para los errores
			int				recording;
			int				force_command;		// el siguiente $( no se prueba como $((

			// Posición de comando
			t_token_type	last_type;
			t_token_type	before_last_type;
			int				command_position;	// la siguiente palabra puede ser el nombre de un comando
			int				prefix_seen;		// ya hay asignaciones o redirecciones delante del comando
			int				redirect_target;	// la siguiente palabra es el destino de una redirección
			int				alias_next;			// un alias acabado en blanco deja expandir la siguiente palabra
			int				case_pattern;		// en los patrones de case

			// Error
			char			*error;
			int				error_line;
		} t_lexer;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	#define LEX_END		-1

	// Lexer
	void		lexer_init(t_lexer *lexer, char *first_line, t_read_line read_line, void *context, int interactive);
	void		lexer_free(t_lexer *lexer);
	t_token		*lexer_next(t_lexer *lexer);

	// Token
	t_token		*token_new(t_lexer *lexer, t_token_type type, int line);
	void		token_free(t_token *token);
	const char	*token_type_name(t_token_type type);
	void		token_dump(const t_token *token);
	void		dump_escaped(const char *value, size_t len, FILE *out);

	// Input
	int			lex_peek(t_lexer *lexer);
	int			lex_peek_at(t_lexer *lexer, size_t offset);
	int			lex_peek_raw(t_lexer *lexer);
	int			lex_advance(t_lexer *lexer);
	int			lex_take(t_lexer *lexer);
	void		lex_unread(t_lexer *lexer, size_t record_start, int line);
	void		lex_push_alias(t_lexer *lexer, const char *name, const char *value);
	int			lex_alias_active(t_lexer *lexer, const char *name);

	// Text
	void		*lex_alloc(size_t size);
	char		*lex_strdup(const char *value);
	void		text_append_char(t_text *text, char c);
	void		text_append(t_text *text, const char *value, size_t len);
	char		*text_take(t_text *text);
	void		text_free(t_text *text);

	// Operator
	t_token		*lex_operator(t_lexer *lexer);
	int			lex_is_metachar(int c);

	// Word
	t_token		*lex_word(t_lexer *lexer);
	void		part_free(t_part *part);

	// Construct
	int			lex_set_error(t_lexer *lexer, const char *message, int line);
	int			scan_command_body(t_lexer *lexer, t_text *out, int start_line);
	int			scan_brace_body(t_lexer *lexer, t_text *out, int start_line);
	int			scan_arithmetic_body(t_lexer *lexer, t_text *out, int start_line);
	int			scan_bracket_body(t_lexer *lexer, t_text *out, int start_line);
	int			scan_backtick_body(t_lexer *lexer, t_text *out, int in_double_quotes, int start_line);
	int			scan_ansi_body(t_lexer *lexer, t_text *out, int start_line);
	int			scan_extglob_body(t_lexer *lexer, t_text *out, int start_line);

#pragma endregion
