#pragma region "Includes"

	#include "parser/parser.h"
	#include "internal/shell.h"
	#include "terminal/terminal.h"

	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Syntax Error"

	// Mismo formato que bash según de dónde venga la entrada:
	//
	//   42sh: -c: line 1: mensaje
	//   script.sh: line 3: mensaje
	//   42sh: line 3: mensaje			(stdin)
	//   42sh: eval: line 1: mensaje
	//   42sh: mensaje					(interactivo)
	void syntax_error_print(const char *filename, const char *message, int line) {
		if (shell.is_eval)						dprintf(2, "%s: eval: line %d: %s\n", shell.name, line, message);
		else if (shell.mode == MD_ARGUMENT)		dprintf(2, "%s: -c: line %d: %s\n", shell.name, line, message);
		else if (shell.mode == MD_FILE)			dprintf(2, "%s: line %d: %s\n", filename, line, message);
		else if (shell.mode == MD_STDIN)		dprintf(2, "%s: line %d: %s\n", shell.name, line, message);
		else									dprintf(2, "%s: %s\n", shell.name, message);
	}

#pragma endregion

#pragma region "Temporary Adapter"

	// Hasta la etapa 2 no hay parser: se lee la entrada entera con el lexer, se informa de sus
	// errores y se convierte el primer comando simple en argv, sin expandir nada

	#pragma region "Word To String"

		static void append_wrapped(t_text *out, const char *open, const t_part *part, const char *close) {
			text_append(out, open, strlen(open));
			text_append(out, part->value, part->len);
			text_append(out, close, strlen(close));
		}

		// Quita las comillas y deja las expansiones como están escritas
		static char *word_to_string(const t_token *token) {
			t_text out = {0};

			for (const t_part *part = token->parts; part; part = part->next) {
				switch (part->type) {
					case PART_LITERAL:		text_append(&out, part->value, part->len);		break;
					case PART_PARAMETER:	append_wrapped(&out, "$", part, "");			break;
					case PART_BRACE:		append_wrapped(&out, "${", part, "}");			break;
					case PART_COMMAND:		append_wrapped(&out, "$(", part, ")");			break;
					case PART_BACKTICK:		append_wrapped(&out, "`", part, "`");			break;
					case PART_ARITHMETIC:	append_wrapped(&out, "$((", part, "))");		break;
					case PART_PROCESS_IN:	append_wrapped(&out, "<(", part, ")");			break;
					case PART_PROCESS_OUT:	append_wrapped(&out, ">(", part, ")");			break;
				}
			}

			return (text_take(&out));
		}

	#pragma endregion

	#pragma region "Add Arg"

		static void ast_add_arg(t_ast *ast, char *arg) {
			char **argv = lex_alloc((ast->argc + 2) * sizeof(char *));

			memcpy(argv, ast->argv, ast->argc * sizeof(char *));
			argv[ast->argc++] = arg;
			argv[ast->argc] = NULL;
			free(ast->argv);
			ast->argv = argv;
		}

	#pragma endregion

	#pragma region "Is Redirection"

		static int is_redirection(t_token_type type) {
			return (type >= TOKEN_LESS && type <= TOKEN_AND_DGREAT);
		}

	#pragma endregion

	#pragma region "Parse"

		// En modo interactivo se lee hasta el final de la línea y en el resto hasta el final de la entrada
		t_ast *parse(char *input, t_read_line read_line, int interactive, const char *filename, int line) {
			t_lexer	lexer;
			t_ast	*ast = ast_create();
			int		collecting = 1;
			int		skip_target = 0;

			lexer_init(&lexer, input, read_line, interactive, line);

			while (1) {
				t_token *token = lexer_next(&lexer);
				t_token_type type = token->type;

				if (type == TOKEN_ERROR) {
					if (!terminal.signal) syntax_error_print(filename, token->text, token->line);
					shell.exit_code = 2;
					ast_free(&ast);
				}
				if (type == TOKEN_ERROR || type == TOKEN_EOF || (type == TOKEN_NEWLINE && interactive)) {
					token_free(token);
					break;
				}

				if (collecting && skip_target) {
					skip_target = 0;
				} else if (collecting && type == TOKEN_WORD) {
					if (ast->argc || !(token->flags & TOKEN_FLAG_ASSIGNMENT)) ast_add_arg(ast, word_to_string(token));
				} else if (collecting && is_redirection(type)) {
					skip_target = 1;
				} else if (type != TOKEN_IO_NUMBER && type != TOKEN_IO_VARNAME) {
					collecting = 0;
				}
				token_free(token);
			}

			lexer_free(&lexer);
			return (ast);
		}

	#pragma endregion

#pragma endregion

#pragma region "Dump Tokens"

	// Volcado de depuración de todos los tokens de la entrada, con SH42_DEBUG_TOKENS.
	// Devuelve 2 si el lexer encuentra un error, como haría un error de sintaxis
	int parse_dump_tokens(char *input, t_read_line read_line, int interactive, const char *filename, int line) {
		t_lexer	lexer;
		int		result = 0;

		lexer_init(&lexer, input, read_line, interactive, line);

		while (1) {
			t_token *token = lexer_next(&lexer);
			t_token_type type = token->type;

			token_dump(token);
			if (type == TOKEN_ERROR) {
				syntax_error_print(filename, token->text, token->line);
				result = 2;
			}
			token_free(token);
			if (type == TOKEN_ERROR || type == TOKEN_EOF) break;
		}

		fflush(stdout);
		lexer_free(&lexer);
		return (result);
	}

#pragma endregion
