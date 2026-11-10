// Fuzzing del lexer y del parser con libFuzzer. Se compila con make fuzz y se lanza con
// tests/fuzz/run.sh. Sustituye a main.c: enlaza todos los objetos del shell salvo ese.
//
// El primer byte de cada entrada elige las opciones y la fuente, y el resto es el texto:
//		bit 0		extglob
//		bit 1		expand_aliases, con los alias de prepare_aliases
//		bits 2-3	0 = -c, 1 = eval, 2 = modo interactivo con historial, 3 = volcado de tokens
//
// Con noexec no se ejecuta nada, así que el resultado solo depende de la entrada. ASan y
// LeakSanitizer comprueban cada entrada por separado

#pragma region "Includes"

	#include "parser/parser.h"
	#include "internal/shell.h"
	#include "terminal/input.h"

	#include <stdint.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Variables"

	extern char **environ;

	typedef enum e_fuzz_mode {
		FUZZ_ARGUMENT,
		FUZZ_EVAL,
		FUZZ_INTERACTIVE,
		FUZZ_TOKENS
	} t_fuzz_mode;

	typedef struct s_fuzz_source {
		const char	*string;
		size_t		offset;
	} t_fuzz_source;

#pragma endregion

#pragma region "Source"

	// Igual que la lectura de -c: una línea cada vez, con su '\n'
	static char *read_fuzz_line(void *context) {
		t_fuzz_source *source = context;
		if (!source->string[source->offset]) return (NULL);

		const char	*start = source->string + source->offset;
		const char	*newline = strchr(start, '\n');
		size_t		len = strlen(start);

		if (newline) len = (size_t)(newline - start) + 1;
		char *line = lex_alloc(len + 1);

		memcpy(line, start, len);
		line[len] = '\0';
		source->offset += len;

		return (line);
	}

#pragma endregion

#pragma region "Modes"

	#pragma region "Interactive"

		// Como interactive_input, sin el editor: cada orden deja su entrada de historial
		static void parse_interactive(const char *text) {
			t_fuzz_source	source = { text, 0 };
			t_text			entry = {0};
			t_parser		parser;
			t_node			*node = NULL;

			char *first_line = read_fuzz_line(&source);
			if (!first_line) return;

			parser_init(&parser, first_line, read_fuzz_line, &source, SOURCE_INTERACTIVE, NULL);
			parser.lexer.history = &entry;

			while (1) {
				t_parse_status status = parser_next(&parser, &node);

				if (status == PARSE_ERROR) lex_history_finish_line(&parser.lexer);
				lex_history_reset(&parser.lexer);
				text_free(&entry);
				if (status != PARSE_OK || !parser_has_input(&parser)) break;
			}

			parser_free(&parser);
			text_free(&entry);
		}

	#pragma endregion

	#pragma region "Tokens"

		static void dump_tokens(const char *text) {
			t_fuzz_source	source = { text, 0 };
			t_parser		parser;

			char *first_line = read_fuzz_line(&source);
			if (!first_line) return;

			parser_init(&parser, first_line, read_fuzz_line, &source, SOURCE_ARGUMENT, NULL);
			parser_dump_tokens(&parser);
			parser_free(&parser);
		}

	#pragma endregion

#pragma endregion

#pragma region "libFuzzer"

	#pragma region "Aliases"

		// Alias que abren construcciones, encadenan otro alias o se llaman a sí mismos
		static void prepare_aliases(void) {
			alias_add("a", "echo ");
			alias_add("b", "if true; then ");
			alias_add("c", "{ ");
			alias_add("d", "a b ");
			alias_add("e", "case x in ");
			alias_add("f", "( ");
			alias_add("g", "\"$(");
			alias_add("h", "cat <<END ");
			alias_add("x", "x");
			alias_add("y", "z ");
			alias_add("z", "y ");
		}

	#pragma endregion

	#pragma region "Initialize"

		int LLVMFuzzerInitialize(int *argc, char ***argv) {
			(void)argc;
			initialize((const char **)*argv, (const char **)environ);
			// Sin startup_parse: el modo y el nombre de los mensajes se ponen a mano
			shell.mode = MD_ARGUMENT;
			shell.message_name = shell.name;
			option_set("noexec", 1, O_SET);
			prepare_aliases();
			return (0);
		}

	#pragma endregion

	#pragma region "Test One Input"

		int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
			if (!size) return (0);

			int		flags = data[0];
			char	*text = malloc(size);
			if (!text) return (0);

			memcpy(text, data + 1, size - 1);
			text[size - 1] = '\0';

			option_set("extglob", (flags & 1) != 0, O_SHOPT);
			option_set("expand_aliases", (flags & 2) != 0, O_SHOPT);

			switch ((flags >> 2) & 3) {
				case FUZZ_ARGUMENT:		run_string(text, SOURCE_ARGUMENT);	break;
				case FUZZ_EVAL:			run_string(text, SOURCE_EVAL);		break;
				case FUZZ_INTERACTIVE:	parse_interactive(text);			break;
				case FUZZ_TOKENS:		dump_tokens(text);					break;
			}

			free(text);
			return (0);
		}

	#pragma endregion

#pragma endregion
