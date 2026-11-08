#pragma once

#pragma region "Includes"

	#include "parser/lexer.h"

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		typedef enum e_node_type {
			NODE_LIST,					// a; b & c
			NODE_AND,					// a && b
			NODE_OR,					// a || b
			NODE_PIPELINE,				// [time] [!] a | b |& c
			NODE_SIMPLE,				// asignaciones, palabras y redirecciones
			NODE_SUBSHELL,				// ( lista )
			NODE_GROUP,					// { lista; }
			NODE_IF,					// if lista; then lista; [elif ...] [else lista;] fi
			NODE_WHILE,					// while lista; do lista; done
			NODE_UNTIL,					// until lista; do lista; done
			NODE_FOR,					// for nombre [in palabras]; do lista; done
			NODE_SELECT,				// select nombre [in palabras]; do lista; done
			NODE_CASE,					// case palabra in patrones) lista ;; ... esac
			NODE_FUNCTION,				// nombre () compuesto, function nombre compuesto
			NODE_ARITH,					// (( expresión ))
			NODE_ARITH_FOR,				// for (( inicio; condición; paso )); do lista; done
			NODE_CONDITIONAL,			// [[ expresión ]]
			NODE_COPROC					// coproc [nombre] comando
		} t_node_type;

		typedef enum e_redir_type {
			REDIR_IN,					// [n]<f
			REDIR_OUT,					// [n]>f
			REDIR_APPEND,				// [n]>>f
			REDIR_CLOBBER,				// [n]>|f
			REDIR_IN_OUT,				// [n]<>f
			REDIR_HEREDOC,				// [n]<<f y [n]<<-f
			REDIR_HERESTRING,			// [n]<<<palabra
			REDIR_DUP_IN,				// [n]<&destino
			REDIR_DUP_OUT,				// [n]>&destino
			REDIR_OUT_ALL,				// &>f y >&f con f no numérico
			REDIR_APPEND_ALL			// &>>f
		} t_redir_type;

		// Destino de <& y >&. Cuando es una palabra con expansiones se decide al ejecutar
		typedef enum e_dup_kind {
			DUP_WORD,					// hay que expandirla para saber qué es
			DUP_FD,						// n>&m
			DUP_CLOSE,					// n>&-
			DUP_MOVE					// n>&m-: duplica y cierra m
		} t_dup_kind;

	#pragma endregion

	#pragma region "Structures"

		typedef struct s_node t_node;

		typedef struct s_word {
			char			*text;				// texto original
			t_part			*parts;
			int				flags;				// TOKEN_FLAG_*
			int				line;
			struct s_word	*next;
		} t_word;

		typedef struct s_heredoc {
			char			*body;				// cuerpo tal cual, sin la línea del delimitador
			int				strip_tabs;			// <<-
			int				expand;				// el delimitador no llevaba comillas
		} t_heredoc;

		typedef struct s_redir {
			t_redir_type	type;
			int				fd;					// descriptor de la izquierda, o -1 para el de por defecto
			char			*fd_variable;		// nombre de {var}, o NULL
			t_word			*target;			// fichero, delimitador, palabra o destino de <& y >&
			t_dup_kind		dup_kind;
			int				dup_fd;				// en DUP_FD y DUP_MOVE
			t_heredoc		*heredoc;			// en REDIR_HEREDOC
			int				line;
			struct s_redir	*next;
		} t_redir;

		typedef struct s_list_item {
			t_node				*node;
			int					background;		// terminado en &
			struct s_list_item	*next;
		} t_list_item;

		typedef struct s_pipe_item {
			t_node				*command;
			int					pipe_stderr;	// unido al siguiente con |&
			struct s_pipe_item	*next;
		} t_pipe_item;

		typedef struct s_case_item {
			t_word				*patterns;
			t_node				*body;			// NULL si el caso está vacío
			t_token_type		terminator;		// TOKEN_DSEMI, TOKEN_SEMI_AMP, TOKEN_DSEMI_AMP o TOKEN_ESAC
			struct s_case_item	*next;
		} t_case_item;

		struct s_node {
			t_node_type		type;
			int				line;
			t_redir			*redirs;			// en orden; en los compuestos, las que van detrás
			union {
				struct { t_list_item *items; }											list;
				struct { t_node *left; t_node *right; }									binary;
				struct { t_pipe_item *commands; int negate; int timed; int posix; }		pipeline;
				struct { t_word *assigns; t_word *words; }								simple;
				struct { t_node *body; }												compound;
				struct { t_node *condition; t_node *then_body; t_node *else_body; }		branch;
				struct { t_node *condition; t_node *body; }								loop;
				struct { char *name; t_word *words; int has_in; t_node *body; }			for_loop;
				struct { t_word *subject; t_case_item *items; }							case_command;
				struct { char *name; t_node *body; }									function;
				struct { char *expression; }											arith;
				struct { char *init; char *condition; char *step; t_node *body; }		arith_for;
				struct { char *name; t_node *body; }									coproc;
			};
		};

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	// Nodos
	t_node		*node_new(t_node_type type, int line);
	void		node_free(t_node *node);
	void		node_dump(const t_node *node);

	// Palabras y redirecciones
	t_word		*word_from_token(t_token *token);
	void		word_free(t_word *word);
	void		redir_free(t_redir *redir);

#pragma endregion
