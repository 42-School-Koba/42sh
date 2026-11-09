#pragma region "Includes"

	#include "parser/lexer.h"

	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "New"

	// El texto del token es lo que el lexer ha ido apuntando desde que empezó a leerlo
	t_token *token_new(t_lexer *lexer, t_token_type type, int line) {
		t_token *token = lex_alloc(sizeof(t_token));
		token->type = type;
		token->flags = 0;
		token->text = text_take(&lexer->record);
		token->parts = NULL;
		token->elements = NULL;
		token->next = NULL;
		token->line = line;

		return (token);
	}

#pragma endregion

#pragma region "Free"

	void token_free(t_token *token) {
		if (!token) return;

		part_free(token->parts);
		token_free_list(token->elements);
		free(token->text);
		free(token);
	}

	// Una lista unida por next, como los elementos de un array
	void token_free_list(t_token *token) {
		while (token) {
			t_token *next = token->next;
			token_free(token);
			token = next;
		}
	}

#pragma endregion

#pragma region "Type Name"

	const char *token_type_name(t_token_type type) {
		static const char *names[] = {
			[TOKEN_WORD] = "WORD",					[TOKEN_IO_NUMBER] = "IO_NUMBER",
			[TOKEN_IO_VARNAME] = "IO_VARNAME",		[TOKEN_ARITH_COMMAND] = "ARITH_COMMAND",
			[TOKEN_NEWLINE] = "NEWLINE",			[TOKEN_SEMI] = "SEMI",
			[TOKEN_AMP] = "AMP",					[TOKEN_AND_IF] = "AND_IF",
			[TOKEN_OR_IF] = "OR_IF",				[TOKEN_PIPE] = "PIPE",
			[TOKEN_PIPE_AMP] = "PIPE_AMP",			[TOKEN_DSEMI] = "DSEMI",
			[TOKEN_SEMI_AMP] = "SEMI_AMP",			[TOKEN_DSEMI_AMP] = "DSEMI_AMP",
			[TOKEN_LPAREN] = "LPAREN",				[TOKEN_RPAREN] = "RPAREN",
			[TOKEN_LESS] = "LESS",					[TOKEN_GREAT] = "GREAT",
			[TOKEN_DGREAT] = "DGREAT",				[TOKEN_CLOBBER] = "CLOBBER",
			[TOKEN_LESSGREAT] = "LESSGREAT",		[TOKEN_DLESS] = "DLESS",
			[TOKEN_DLESSDASH] = "DLESSDASH",		[TOKEN_TLESS] = "TLESS",
			[TOKEN_LESSAND] = "LESSAND",			[TOKEN_GREATAND] = "GREATAND",
			[TOKEN_AND_GREAT] = "AND_GREAT",		[TOKEN_AND_DGREAT] = "AND_DGREAT",
			[TOKEN_IF] = "IF",						[TOKEN_THEN] = "THEN",
			[TOKEN_ELSE] = "ELSE",					[TOKEN_ELIF] = "ELIF",
			[TOKEN_FI] = "FI",						[TOKEN_DO] = "DO",
			[TOKEN_DONE] = "DONE",					[TOKEN_CASE] = "CASE",
			[TOKEN_ESAC] = "ESAC",					[TOKEN_WHILE] = "WHILE",
			[TOKEN_UNTIL] = "UNTIL",				[TOKEN_FOR] = "FOR",
			[TOKEN_SELECT] = "SELECT",				[TOKEN_IN] = "IN",
			[TOKEN_FUNCTION] = "FUNCTION",			[TOKEN_TIME] = "TIME",
			[TOKEN_COPROC] = "COPROC",				[TOKEN_LBRACE] = "LBRACE",
			[TOKEN_RBRACE] = "RBRACE",				[TOKEN_BANG] = "BANG",
			[TOKEN_DLBRACKET] = "DLBRACKET",		[TOKEN_DRBRACKET] = "DRBRACKET",
			[TOKEN_EOF] = "EOF",					[TOKEN_ERROR] = "ERROR",
		};

		if (type > TOKEN_ERROR || !names[type]) return ("UNKNOWN");
		return (names[type]);
	}

#pragma endregion

#pragma region "Dump"

	#pragma region "Escaped"

		// Muestra los caracteres de control de forma visible para que el volcado ocupe una línea por token
		void dump_escaped(const char *value, size_t len, FILE *out) {
			for (size_t i = 0; i < len; ++i) {
				unsigned char c = value[i];
				if (c == '\n')				fputs("\\n", out);
				else if (c == '\t')			fputs("\\t", out);
				else if (c == '\\')			fputs("\\\\", out);
				else if (c < 32 || c == 127)	fprintf(out, "\\x%02x", c);
				else						fputc(c, out);
			}
		}

	#pragma endregion

	#pragma region "Part"

		static void dump_part(const t_part *part, FILE *out) {
			static const char *kinds[] = {
				[PART_LITERAL] = "lit",			[PART_PARAMETER] = "param",
				[PART_BRACE] = "brace",			[PART_COMMAND] = "cmd",
				[PART_BACKTICK] = "tick",		[PART_ARITHMETIC] = "arith",
				[PART_PROCESS_IN] = "procin",	[PART_PROCESS_OUT] = "procout",
			};

			if (part->quote == QUOTE_DOUBLE) fputc('"', out);
			if (part->quote == QUOTE_SINGLE) fputc('\'', out);
			fprintf(out, "%s{", kinds[part->type]);
			dump_escaped(part->value, part->len, out);
			fputc('}', out);
		}

	#pragma endregion

	#pragma region "Token"

		// Una línea por token: línea, tipo, texto y, en las palabras que no son un literal
		// sin comillas, sus segmentos detrás de "=". Lo usa SH42_DEBUG_TOKENS
		void token_dump(const t_token *token) {
			FILE *out = stdout;

			fprintf(out, "%d %s", token->line, token_type_name(token->type));
			if (token->text && *token->text && token->type != TOKEN_EOF) {
				fputc(' ', out);
				dump_escaped(token->text, strlen(token->text), out);
			}
			if (token->flags & TOKEN_FLAG_ASSIGNMENT) fputs(" [asig]", out);
			if (token->flags & TOKEN_FLAG_ARRAY) fputs(" [array]", out);

			const t_part *part = token->parts;
			int plain = (part && !part->next && part->type == PART_LITERAL && part->quote == QUOTE_NONE);
			if (part && !plain) {
				fputs(" =", out);
				for (; part; part = part->next) {
					fputc(' ', out);
					dump_part(part, out);
				}
			}
			fputc('\n', out);

			// Los elementos de un array, debajo y sangrados
			for (const t_token *element = token->elements; element; element = element->next) {
				fputs("  ", out);
				token_dump(element);
			}
		}

	#pragma endregion

#pragma endregion
