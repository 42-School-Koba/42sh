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

		// Contexto de lex_segments: cómo se leen el texto de ${x:-palabra}, los patrones y los heredocs
		typedef enum e_segment_mode {
			SEGMENT_WORD,				// como una palabra, pero los blancos y los operadores son texto
			SEGMENT_DOUBLE,				// dentro de comillas dobles: ' es texto y " no hace nada
			SEGMENT_BRACE,				// ${x:-palabra} entre comillas dobles: como SEGMENT_DOUBLE, y
										// $'...' y $"..." según extquote
			SEGMENT_ARITH,				// $(( )), (( )) y for (( )): como SEGMENT_DOUBLE, pero el $ de
										// $'...' y $"..." se quita ($'1' es '1' y $"1" es 1)
			SEGMENT_MESSAGE,			// ${x:?palabra} entre comillas dobles: como una palabra, pero sin
										// extquote el $ de $'...' y $"..." es texto
			SEGMENT_HEREDOC				// cuerpo de un heredoc: solo $, ` y la barra delante de $, ` o barra
		} t_segment_mode;

		enum e_token_flag {
			TOKEN_FLAG_QUOTED		= 1 << 0,	// la palabra lleva comillas o \ en algún punto
			TOKEN_FLAG_ASSIGNMENT	= 1 << 1,	// nombre=valor en posición de asignación
			TOKEN_FLAG_ARRAY		= 1 << 2,	// nombre=(...): los elementos van en elements
			TOKEN_FLAG_KEYWORD		= 1 << 3,	// nombre=valor detrás del comando: con set -k es una asignación
		};

	#pragma endregion

	#pragma region "Structures"

		typedef struct s_text {
			char			*value;
			size_t			len;
			size_t			capacity;
		} t_text;

		// Las líneas que siguen a la orden y que son el cuerpo de un heredoc de una sustitución sin
		// salto de línea dentro: $(cat <<EOF). Como bash, se añaden al texto de la sustitución, y
		// también al de las que la contienen (outer). La comparten el segmento y los heredocs
		// pendientes, con un contador, porque cualquiera de los dos puede desaparecer antes
		typedef struct s_heredoc_tail {
			t_text					text;
			int						refs;
			struct s_heredoc_tail	*outer;
		} t_heredoc_tail;

		// Un segmento de una palabra. El texto de una expansión es su contenido sin delimitadores:
		// "x" para $x, "cmd" para $(cmd) y "1+2" para $((1+2))
		typedef struct s_part {
			t_part_type		type;
			t_quote			quote;
			char			*value;
			size_t			len;
			t_heredoc_tail	*bodies;			// en $(...), los cuerpos de sus heredocs sin cerrar, o NULL
			int				dparen;				// $(...) que salió de un $(( que no era aritmética
			struct s_part	*next;
		} t_part;

		typedef struct s_token {
			t_token_type	type;
			int				flags;
			char			*text;				// texto original, o el mensaje en TOKEN_ERROR
			t_part			*parts;				// solo en TOKEN_WORD
			struct s_token	*elements;			// elementos de nombre=(...), unidos por next
			struct s_token	*next;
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

		// Cuerpo de un heredoc. Lo rellena el lexer al llegar al salto de línea que sigue a <<
		typedef struct s_heredoc {
			char			*delimiter;			// sin comillas
			char			*body;				// sin la línea del delimitador; con <<-, sin tabuladores iniciales
			int				strip_tabs;			// <<-
			int				expand;				// el delimitador no llevaba comillas
			int				line;				// línea tras la que empieza el cuerpo, para el aviso de fin de entrada
		} t_heredoc;

		// Heredoc apuntado por el parser que espera su cuerpo
		typedef struct s_pending_heredoc {
			t_heredoc					*heredoc;		// dónde guardar el cuerpo, o NULL para descartarlo
			char						*delimiter;
			int							strip_tabs;
			int							expand;
			t_heredoc_tail				*bodies;		// de una sustitución que ya se cerró: dónde añadir el cuerpo
			struct s_pending_heredoc	*next;
		} t_pending_heredoc;

		// Devuelve la siguiente línea de la entrada con su '\n', o NULL al final
		typedef char *(*t_read_line)(void *context);

		typedef struct s_lexer {
			t_input			*input;
			t_read_line		read_line;
			void			*context;			// se pasa a read_line
			int				source_end;			// read_line ya ha devuelto NULL
			int				interactive;
			int				echo_input;		// set -v: cada línea leída sale por stderr (no en las sustituciones)
			int				line;				// línea del siguiente carácter de la entrada
			int				ends_in_newline;	// el último carácter leído de la entrada es '\n'
			int				input_read;			// se ha leído algo de la entrada
			int				virtual_newline;	// ya se ha dado el salto de línea que falta al final
			t_text			record;				// texto original del token en curso
			t_text			line_text;			// línea física de la entrada que se está leyendo, para los errores
			int				recording;
			int				double_construct;	// leyendo ${...}, $((...)) o $[...] entre comillas dobles

			// Posición de comando
			t_token_type	last_type;
			t_token_type	before_last_type;
			t_token_type	third_last_type;
			int				command_position;	// la siguiente palabra puede ser el nombre de un comando
			int				prefix_seen;		// ya hay asignaciones o redirecciones delante del comando
			int				redirect_target;	// la siguiente palabra es el destino de una redirección
			int				alias_next;			// un alias acabado en blanco deja expandir la siguiente palabra
			int				case_pattern;		// en los patrones de case
			int				after_pipe;			// detrás de | o |& (1) y de un salto de línea (2): time no es reservada
			int				declaration;		// el comando es declare, typeset, local, export o readonly
			int				in_array;			// leyendo los elementos de nombre=(...)

			// [[ ]]
			int				conditional;		// dentro de [[ ]]: sin reservadas, alias ni descriptores
			int				cond_pattern;		// la palabra siguiente es un patrón: extglob activo
			int				cond_regex;			// la palabra siguiente es el patrón de =~

			// Heredocs y sustituciones
			t_pending_heredoc	*heredocs;		// en orden, esperando el siguiente salto de línea
			t_heredoc_tail		*closed_bodies;	// de la sustitución que se acaba de cerrar, para su segmento
			int				heredoc_end_line;	// última línea de los cuerpos leídos tras el último token, o 0
			t_text			*capture;			// texto de la entrada de la sustitución en curso, o NULL
			void			*parser;			// parser que analiza $(...), o NULL para buscar solo el cierre

			// Historial
			t_text			*history;			// texto de la orden en curso para el historial, o NULL
			int				history_newline;	// cómo unir la línea siguiente a la anterior
			int				nesting;			// dentro de comillas o de una construcción como $(
			int				continuation;		// se está quitando una continuación con barra invertida
			int				comment_seen;		// la línea actual tiene un comentario
			int				history_line_quoted;	// sin cmdhist: la línea actual empezó dentro de comillas o de un heredoc
			int				reading_heredoc;	// se está leyendo el cuerpo de un heredoc
			int				quote;				// comillas abiertas (' o ") al pedir una línea, para la expansión del historial
			int				depth;				// construcciones y compuestos abiertos, hasta LEX_MAX_DEPTH
			// Error
			char			*error;				// "" si el parser ya ha informado del error
			int				error_line;
			int				error_show_line;	// el mensaje lleva detrás la línea, como un error de sintaxis
		} t_lexer;

		// Estado que se guarda al analizar una sustitución $(...) y se recupera al terminarla
		typedef struct s_lexer_context {
			t_token_type		last_type;
			t_token_type		before_last_type;
			t_token_type		third_last_type;
			int					command_position;
			int					prefix_seen;
			int					redirect_target;
			int					alias_next;
			int					case_pattern;
			int					after_pipe;
			int					recording;
			t_text				record;
			t_text				*capture;
			t_pending_heredoc	*heredocs;
		} t_lexer_context;

		// Posición a la que volver cuando $(( o (( resultan no ser aritmética
		typedef struct s_lex_mark {
			size_t			record_len;
			size_t			capture_len;
			int				line;
		} t_lex_mark;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	#define LEX_END		-1
	// Construcciones y comandos compuestos abiertos a la vez. Más allá se da un error de sintaxis
	// en vez de agotar la pila, que es lo que le pasa a bash con $( o [[ ( muy anidados
	#define LEX_MAX_DEPTH	1000

	// Lexer
	void		lexer_init(t_lexer *lexer, char *first_line, t_read_line read_line, void *context, int interactive);
	void		lexer_free(t_lexer *lexer);
	t_token		*lexer_next(t_lexer *lexer);
	int			lex_assignment_end(const char *text);
	void		lex_set_conditional(t_lexer *lexer, int enabled);

	// Token
	t_token		*token_new(t_lexer *lexer, t_token_type type, int line);
	void		token_free(t_token *token);
	void		token_free_list(t_token *token);
	const char	*token_type_name(t_token_type type);
	void		token_dump(const t_token *token);
	void		dump_escaped(const char *value, size_t len, FILE *out);

	// Input
	int			lex_peek(t_lexer *lexer);
	int			lex_peek_at(t_lexer *lexer, size_t offset);
	int			lex_peek_raw(t_lexer *lexer);
	int			lex_advance(t_lexer *lexer);
	int			lex_take(t_lexer *lexer);
	t_lex_mark	lex_mark(t_lexer *lexer);
	void		lex_unread(t_lexer *lexer, t_lex_mark mark);
	void		lex_push_text(t_lexer *lexer, const char *text);
	void		lex_replace(t_lexer *lexer, t_lex_mark mark, const char *text);
	void		lex_rewrite(t_lexer *lexer, t_lex_mark mark, const char *text);
	void		lex_push_alias(t_lexer *lexer, const char *name, const char *value);
	int			lex_alias_active(t_lexer *lexer, const char *name);
	size_t		lex_line_column(const t_lexer *lexer);
	void		lex_append_line(t_lexer *lexer, char *line);
	// Historial
	void		lex_history_finish_line(t_lexer *lexer);
	void		lex_history_reset(t_lexer *lexer);

	// Text
	int			lex_is_reserved(const char *word);
	void		*lex_alloc(size_t size);
	char		*lex_strdup(const char *value);
	void		lex_echo_line(const t_lexer *lexer, const char *line);
	void		text_append_char(t_text *text, char c);
	void		text_append(t_text *text, const char *value, size_t len);
	void		text_append_repeat(t_text *text, char c, size_t count);
	char		*text_take(t_text *text);
	void		text_free(t_text *text);

	// Operator
	t_token		*lex_operator(t_lexer *lexer);
	int			lex_is_metachar(int c);

	// Word
	t_token		*lex_word(t_lexer *lexer);
	void		part_free(t_part *part);
	t_part		*lex_segments(const char *text, size_t len, t_segment_mode mode, int *error);

	// Heredoc
	void		lex_expect_heredoc(t_lexer *lexer, t_heredoc *heredoc, const char *word, int strip_tabs, int expand);
	void		lex_add_heredoc(t_lexer *lexer, t_heredoc *heredoc, const char *word);
	void		lex_read_heredocs(t_lexer *lexer);
	void		lex_read_heredocs_after_line(t_lexer *lexer);
	void		lex_detach_heredocs(t_pending_heredoc *list);
	void		lex_drop_heredocs(t_pending_heredoc **list);
	void		heredoc_tail_release(t_heredoc_tail *tail);
	void		lex_quiet_unterminated(void);
	int			lex_last_line(const t_lexer *lexer);
	void		heredoc_free(t_heredoc *heredoc);
	char		*heredoc_delimiter(const char *text);

	// Sustituciones
	void		lex_enter_substitution(t_lexer *lexer, t_lexer_context *saved, t_text *capture);
	void		lex_leave_substitution(t_lexer *lexer, t_lexer_context *saved);

	// Las implementa el parser: analizan $(...) y muestran los avisos con el formato de los errores
	int			parse_substitution(t_lexer *lexer, t_text *out, int start_line);
	void		parser_warning(t_lexer *lexer, const char *message, int line);

	// Construct
	int			lex_set_error(t_lexer *lexer, const char *message, int line);
	int			lex_eof_line(t_lexer *lexer);
	int			lex_too_deep(const t_lexer *lexer);
	int			lex_depth_enter(t_lexer *lexer);
	void		lex_depth_leave(t_lexer *lexer);
	int			scan_command_body(t_lexer *lexer, t_text *out, int start_line);
	int			scan_dparen_command_body(t_lexer *lexer, t_text *out, int start_line);
	int			lex_substitution_unclosed(const char *text);
	int			scan_brace_body(t_lexer *lexer, t_text *out, int start_line);
	int			scan_arithmetic_body(t_lexer *lexer, t_text *out, int start_line);
	int			scan_bracket_body(t_lexer *lexer, t_text *out, int start_line);
	int			scan_backtick_body(t_lexer *lexer, t_text *out, int in_double_quotes, int start_line);
	int			scan_ansi_body(t_lexer *lexer, t_text *out, int start_line);
	int			scan_extglob_body(t_lexer *lexer, t_text *out, int start_line);

#pragma endregion
