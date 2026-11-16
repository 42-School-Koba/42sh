#pragma region "Includes"

	#include "parser/parser.h"
	#include "internal/shell.h"
	#include "executor/function.h"
	#include "terminal/terminal.h"

	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Variables"

	// Parser activo más interno. Cada uno apunta al anterior, así un exit en mitad de un eval
	// puede liberarlos todos
	static t_parser *g_active;

#pragma endregion

#pragma region "Lifecycle"

	#pragma region "Init"

		// first_line pasa a ser del parser. read_line da las líneas siguientes cuando hacen falta
		void parser_init(t_parser *parser, char *first_line, t_read_line read_line, void *context, t_input_source source, const char *filename) {
			memset(parser, 0, sizeof(t_parser));
			lexer_init(&parser->lexer, first_line, read_line, context, source == SOURCE_INTERACTIVE);
			parser->lexer.parser = parser;
			parser->source = source;
			parser->filename = filename;
			parser->outer = g_active;
			g_active = parser;
		}

	#pragma endregion

	#pragma region "Free"

		void parser_free(t_parser *parser) {
			token_free(parser->token);
			node_free(parser->current);
			lexer_free(&parser->lexer);
			parser->token = NULL;
			parser->current = NULL;

			if (g_active == parser) {
				g_active = parser->outer;
				return;
			}
			for (t_parser *inner = g_active; inner; inner = inner->outer) {
				if (inner->outer == parser) {
					inner->outer = parser->outer;
					return;
				}
			}
		}

		void parser_free_all(void) {
			while (g_active) parser_free(g_active);
		}

	#pragma endregion

#pragma endregion

#pragma region "Tokens"

	#pragma region "Peek"

		// El token adelantado se lee solo cuando se necesita. Así, tras el salto de línea que
		// cierra una orden, no se pide otra línea al usuario
		t_token *parser_peek(t_parser *parser) {
			if (!parser->token) parser->token = lexer_next(&parser->lexer);
			return (parser->token);
		}

		t_token_type parser_peek_type(t_parser *parser) {
			return (parser_peek(parser)->type);
		}

	#pragma endregion

	#pragma region "Take"

		// Devuelve el token actual, que pasa a ser del llamador
		t_token *parser_take(t_parser *parser) {
			t_token *token = parser_peek(parser);
			parser->token = NULL;
			return (token);
		}

		void parser_skip(t_parser *parser) {
			token_free(parser_take(parser));
		}

		void parser_skip_newlines(t_parser *parser) {
			while (parser_peek_type(parser) == TOKEN_NEWLINE) parser_skip(parser);
		}

	#pragma endregion

#pragma endregion

#pragma region "Input Cut"

	// Ctrl+C o el plazo de TMOUT han cortado la orden que se estaba escribiendo: no hay error
	// que mostrar
	static int input_cut(const t_parser *parser) {
		return (parser->source == SOURCE_INTERACTIVE && (terminal.signal == 2 || terminal.timed_out));
	}

#pragma endregion

#pragma region "Errors"

	#pragma region "Print"

		// Una sustitución de comandos lleva delante el script en el que está, o el nombre del shell
		static const char *substitution_base(const t_parser *parser) {
			while (parser && (parser->source == SOURCE_EVAL || parser->source == SOURCE_SUBSTITUTION)) parser = parser->outer;
			if (parser && parser->source == SOURCE_FILE) return (parser->filename);
			return (shell.name);
		}

		// Lo que va entre el nombre y el número de línea: ": line " o, con gnu_errfmt, ":", como
		// error_prolog de bash. Los errores de un builtin (builtin_error) no siguen la opción
		static const char *line_separator(int builtin) {
			if (shell.options.gnu_errfmt && !builtin) return (":");
			return (": line ");
		}

		// El de un eval lleva el nombre de la entrada desde la que se llama, como bash: el script,
		// el fichero donde se definió la función o "environment" con -c
		static void eval_prefix(char *out, size_t size, const char *at, int line) {
			char name[4096];

			parser_runtime_name(name, sizeof(name));
			snprintf(out, size, "%s: eval%s%d", name, at, line);
		}

		// Stdin, como parser_error de bash: el nombre de los mensajes ($0) y, si ya no es el del
		// shell (BASH_ARGV0=otro), también el de la entrada
		static void stdin_prefix(char *out, size_t size, const char *at, int line) {
			if (strcmp(shell.message_name, shell.name))	snprintf(out, size, "%s: %s%s%d", shell.message_name, shell.name, at, line);
			else										snprintf(out, size, "%s%s%d", shell.name, at, line);
		}

		// Mismo formato que bash. Fuera del modo interactivo, la segunda línea repite la línea del
		// error. Con -c, el nombre es el de los mensajes: el $0 dado a -c o el de BASH_ARGV0
		static void print_error(const t_parser *parser, const char *message, int line, int show_line) {
			char prefix[4096];

			const char *at = line_separator(0);
			switch (parser->source) {
				case SOURCE_INTERACTIVE:	snprintf(prefix, sizeof(prefix), "%s", shell.name);								break;
				case SOURCE_ARGUMENT:		snprintf(prefix, sizeof(prefix), "%s: -c%s%d", shell.message_name, at, line);		break;
				case SOURCE_FILE:			snprintf(prefix, sizeof(prefix), "%s%s%d", parser->filename, at, line);			break;
				case SOURCE_STDIN:			stdin_prefix(prefix, sizeof(prefix), at, line);									break;
				case SOURCE_EVAL:			eval_prefix(prefix, sizeof(prefix), at, line);									break;
				case SOURCE_SUBSTITUTION:
					snprintf(prefix, sizeof(prefix), "%s: command substitution%s%d", substitution_base(parser->outer), at, line);
					break;
			}

			dprintf(2, "%s: %s\n", prefix, message);
			if (!show_line || parser->source == SOURCE_INTERACTIVE) return;

			const t_text *text = &parser->lexer.line_text;
			const char *value = text->value;
			if (!value) value = "";
			dprintf(2, "%s: `%.*s'\n", prefix, (int)text->len, value);
		}

	#pragma endregion

	#pragma region "Warning"

		// Avisos del lexer, como un heredoc sin delimitador. bash no pone -c ni eval delante
		void parser_warning(t_lexer *lexer, const char *message, int line) {
			const t_parser *parser = lexer->parser;

			const char *at = line_separator(0);
			if (!parser || parser->source == SOURCE_INTERACTIVE)	dprintf(2, "%s: warning: %s\n", shell.name, message);
			else if (parser->source == SOURCE_FILE)				dprintf(2, "%s%s%d: warning: %s\n", parser->filename, at, line, message);
			else												dprintf(2, "%s%s%d: warning: %s\n", shell.message_name, at, line, message);
		}

	#pragma endregion

	#pragma region "Error"

		// Informa del error en el token actual. Solo se muestra el primero, y devuelve NULL
		// para poder escribir return (parser_error(parser)). Los nodos que esperaban un heredoc
		// se van a liberar, así que sus cuerpos ya no se guardan en ellos
		void *parser_error(t_parser *parser) {
			t_lexer *lexer = &parser->lexer;

			lex_detach_heredocs(lexer->heredocs);
			lex_set_conditional(lexer, 0);
			if (parser->error) return (lex_drop_heredocs(&lexer->heredocs), NULL);

			// El final de la entrada dentro de $(...) es un error del lexer, como en bash: lo
			// devuelve el token de la palabra que contiene la sustitución
			const t_token *token = parser_peek(parser);
			if (token->type == TOKEN_EOF && parser->substitution) return (lex_drop_heredocs(&lexer->heredocs), NULL);

			parser->error = 1;
			if (input_cut(parser)) return (lex_drop_heredocs(&lexer->heredocs), NULL);

			// Un texto vacío es un error que ya se ha mostrado dentro de una sustitución
			if (token->type == TOKEN_ERROR) {
				lex_drop_heredocs(&lexer->heredocs);
				if (*token->text) print_error(parser, token->text, token->line, lexer->error_show_line);
				return (NULL);
			}
			if (token->type == TOKEN_EOF) {
				print_error(parser, "syntax error: unexpected end of file", token->line, 0);
				return (NULL);
			}

			// Como bash, antes de informar se leen los cuerpos pendientes, salvo dentro de $(...).
			// El número de línea pasa a ser el de la última línea leída
			if (parser->substitution)	lex_drop_heredocs(&lexer->heredocs);
			else						lex_read_heredocs_after_line(lexer);

			int line = token->line;
			if (lexer->heredoc_end_line) line = lexer->heredoc_end_line;

			const char *text = token->text;
			if (token->type == TOKEN_NEWLINE) text = "newline";

			char *message = lex_alloc(strlen(text) + 64);
			sprintf(message, "syntax error near unexpected token `%s'", text);
			print_error(parser, message, line, 1);
			free(message);

			return (NULL);
		}

	#pragma endregion

#pragma endregion

#pragma region "Custom Errors"

	#pragma region "Message"

		// Un mensaje con el prefijo de los errores de sintaxis, sin marcar todavía el error.
		// Si ya se ha informado de otro, o Ctrl+C ha cortado la entrada, no se muestra
		void parser_message(t_parser *parser, const char *message, int line, int show_line) {
			if (parser->error) return;
			if (input_cut(parser)) return;

			print_error(parser, message, line, show_line);
		}

	#pragma endregion

	#pragma region "Fail"

		// Marca el error después de haber mostrado mensajes propios con parser_message
		void *parser_fail(t_parser *parser) {
			lex_detach_heredocs(parser->lexer.heredocs);
			lex_drop_heredocs(&parser->lexer.heredocs);
			lex_set_conditional(&parser->lexer, 0);
			parser->error = 1;
			return (NULL);
		}

	#pragma endregion

	#pragma region "Near Text"

		// El texto que bash señala en "syntax error near": desde la posición de lectura se retrocede
		// sobre los blancos y después hasta el blanco, ;, | o & anterior. Es lo que hace bash con
		// error_token_from_text sobre la línea actual
		char *parser_near_text(const t_parser *parser) {
			const t_text	*line = &parser->lexer.line_text;
			const char		*text = line->value;
			size_t			i = lex_line_column(&parser->lexer);
			size_t			end = 0;

			if (!text || !line->len) return (lex_strdup(""));
			if (i > line->len) i = line->len;
			if (i && !text[i]) i--;

			while (i && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n')) i--;
			if (i) end = i + 1;
			while (i && !strchr(" \n\t;|&", text[i])) i--;
			while (i != end && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n')) i++;

			if (!end) end = i + 1;
			char *result = lex_alloc(end - i + 1);
			memcpy(result, text + i, end - i);
			result[end - i] = '\0';
			return (result);
		}

	#pragma endregion

#pragma endregion

#pragma region "Messages"

	#pragma region "Message Parser"

		// La entrada de la que son los mensajes: la del parser activo saltando los eval, salvo que
		// antes se llegue al que estaba activo al llamar a la función en curso. Entonces los
		// mensajes son de la función (in_function), hasta que se lea otro fichero con .
		static const t_parser *message_parser(int *in_function) {
			const t_parser	*parser = g_active;
			const void		*call_parser = function_call_parser();

			while (parser && parser != call_parser && (parser->source == SOURCE_EVAL || parser->source == SOURCE_SUBSTITUTION)) parser = parser->outer;
			*in_function = (call_parser && parser == call_parser);
			return (parser);
		}

	#pragma endregion

	#pragma region "Active"

		const t_parser *parser_active(void) {
			return (g_active);
		}

	#pragma endregion

	#pragma region "Source Name"

		// El fichero al que pertenece lo que se ejecuta, como BASH_SOURCE: el script o el fichero
		// de un ., "main" desde stdin o en modo interactivo y "environment" con -c, como en bash.
		// Dentro de una función, el de la función
		const char *parser_source_name(void) {
			int				in_function = 0;
			const t_parser	*parser = message_parser(&in_function);

			if (in_function)							return (function_call_source());
			if (!parser)								return ("main");
			if (parser->source == SOURCE_FILE)			return (parser->filename);
			if (parser->source == SOURCE_ARGUMENT)		return ("environment");
			return ("main");
		}

	#pragma endregion

	#pragma region "Runtime Prefix"

		// Prefijo de los errores de ejecución, como en bash: "42sh: line N" con -c o stdin (o el
		// $0 dado a -c, como en 42sh -c 'orden' nombre),
		// "fichero: line N" en un script o en un fichero leído con . y solo "42sh" en modo
		// interactivo, también en un . o con -i y -c o un script (error_prolog de bash). Un eval
		// usa el de la entrada que lo llama. Dentro de una función, el
		// fichero donde se definió: "main" desde stdin y "environment" con -c. En la primera
		// línea de una función importada del entorno, que es la 0, sin número, como bash
		void parser_runtime_prefix(char *out, size_t size) {
			int				in_function = 0;
			const t_parser	*parser = message_parser(&in_function);

			const char *at = line_separator(shell.builtin_running);
			if (shell.interactive) {
				snprintf(out, size, "%s", shell.name);
				return;
			}
			// Un eval sin entrada debajo, como la trampa EXIT al acabar el script: el nombre de la
			// entrada principal, como bash, y la línea dentro del texto de la trampa
			if (!parser && g_active && shell.mode == MD_FILE && shell.startup.script)	snprintf(out, size, "%s%s%d", shell.startup.script, at, shell.lineno);
			else if (!parser && g_active && !shell.interactive)			snprintf(out, size, "%s%s%d", shell.message_name, at, shell.lineno);
			else if (!parser || parser->source == SOURCE_INTERACTIVE)				snprintf(out, size, "%s", shell.name);
			else if (in_function && shell.lineno <= 0)			snprintf(out, size, "%s", function_call_source());
			else if (in_function)								snprintf(out, size, "%s%s%d", function_call_source(), at, shell.lineno);
			else if (parser->source == SOURCE_FILE)				snprintf(out, size, "%s%s%d", parser->filename, at, shell.lineno);
			else												snprintf(out, size, "%s%s%d", shell.message_name, at, shell.lineno);
		}

		// El mismo prefijo sin el número de línea, como el de sys_error de bash: los errores del
		// sistema (fork, pipe, dup) dicen solo "42sh", el script o el fichero de la función
		void parser_runtime_name(char *out, size_t size) {
			int				in_function = 0;
			const t_parser	*parser = message_parser(&in_function);

			if (!parser || parser->source == SOURCE_INTERACTIVE)	snprintf(out, size, "%s", shell.name);
			else if (in_function)								snprintf(out, size, "%s", function_call_source());
			else if (parser->source == SOURCE_FILE)				snprintf(out, size, "%s", parser->filename);
			else												snprintf(out, size, "%s", shell.message_name);
		}

	#pragma endregion

#pragma endregion

#pragma region "Next"

	// Lee la siguiente orden completa: una lista terminada en salto de línea o en el final de
	// la entrada. El nodo sigue siendo del parser hasta la siguiente llamada o hasta parser_free
	t_parse_status parser_next(t_parser *parser, t_node **node) {
		*node = NULL;
		node_free(parser->current);
		parser->current = NULL;
		if (parser->error) return (PARSE_ERROR);

		// Una línea vacía o con solo un comentario. En modo interactivo no se sigue leyendo
		if (parser->source == SOURCE_INTERACTIVE && parser_peek_type(parser) == TOKEN_NEWLINE) {
			parser_skip(parser);
			return (PARSE_OK);
		}
		parser_skip_newlines(parser);

		t_token_type type = parser_peek_type(parser);
		if (type == TOKEN_EOF) return (PARSE_EOF);
		if (type == TOKEN_ERROR) return (parser_error(parser), PARSE_ERROR);

		t_node *list = parse_list(parser);
		if (!list) return (parser_error(parser), PARSE_ERROR);

		type = parser_peek_type(parser);
		if (type != TOKEN_NEWLINE && type != TOKEN_EOF) {
			node_free(list);
			return (parser_error(parser), PARSE_ERROR);
		}
		if (type == TOKEN_NEWLINE) parser_skip(parser);

		parser->current = list;
		*node = list;
		return (PARSE_OK);
	}

#pragma endregion

#pragma region "Has Input"

	// Queda texto ya leído sin analizar, como las líneas siguientes de un pegado.
	// No lee nada más de la entrada
	int parser_has_input(const t_parser *parser) {
		if (parser->token) return (1);

		for (const t_input *input = parser->lexer.input; input; input = input->next)
			if (input->position < input->len) return (1);
		return (0);
	}

#pragma endregion

#pragma region "Dump Tokens"

	// Volcado de todos los tokens de la entrada, con SH42_DEBUG_TOKENS.
	// Devuelve 2 si el lexer encuentra un error, como un error de sintaxis
	// Los << se apuntan aquí mismo para que los cuerpos de los heredocs no salgan como tokens
	int parser_dump_tokens(t_parser *parser) {
		t_token_type previous = TOKEN_NEWLINE;

		while (1) {
			t_token			*token = parser_take(parser);
			t_token_type	type = token->type;

			if (type == TOKEN_WORD && (previous == TOKEN_DLESS || previous == TOKEN_DLESSDASH))
				lex_expect_heredoc(&parser->lexer, NULL, token->text, previous == TOKEN_DLESSDASH, !(token->flags & TOKEN_FLAG_QUOTED));
			previous = type;

			token_dump(token);
			fflush(stdout);
			if (type == TOKEN_ERROR && *token->text) print_error(parser, token->text, token->line, 0);
			token_free(token);

			if (type == TOKEN_ERROR) return (2);
			if (type == TOKEN_EOF) return (0);
		}
	}

#pragma endregion
