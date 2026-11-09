#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "terminal/readinput/history.h"
	#include "terminal/readinput/prompt.h"
	#include "terminal/readinput/readinput.h"
	#include "executor/executor.h"
	#include "parser/parser.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

#pragma endregion

#pragma region "Sources"

	// El parser pide las líneas de una en una, cuando las necesita. Cada una conserva su '\n',
	// salvo la última de una cadena o de un fichero que no lo tenga. Cada fuente lleva su propio
	// contexto, así un eval dentro de un script no pisa la lectura del script

	typedef struct s_string_source {
		const char	*string;
		size_t		offset;
	} t_string_source;

	#pragma region "String"

		// -c y eval
		static char *read_string_line(void *context) {
			t_string_source *source = context;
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

	#pragma region "File"

		// Scripts y stdin
		static char *read_fd_line(void *context) {
			char *line = get_next_line(*(int *)context);

			if (line && shell.options.histexpand) expand_history(&line, 0);
			return (line);
		}

	#pragma endregion

	#pragma region "Interactive"

		// readinput devuelve la línea sin '\n'. Se le añade para que el lexer vea el final de línea
		static char *with_newline(char *input) {
			size_t	len = strlen(input);
			char	*line = lex_alloc(len + 2);

			memcpy(line, input, len);
			line[len] = '\n';
			line[len + 1] = '\0';
			free(input);

			return (line);
		}

		// Líneas de continuación con PS2. El contexto acumula la orden entera para el historial
		static char *read_interactive_line(void *context) {
			t_text	*full_input = context;
			char	*input = readinput(prompt_PS2);

			if (terminal.signal == 2) {
				free(input);
				return (NULL);
			}
			if (!input) return (NULL);

			text_append_char(full_input, '\n');
			text_append(full_input, input, strlen(input));
			return (with_newline(input));
		}

	#pragma endregion

#pragma endregion

#pragma region "Run"

	static void run_node(const t_node *node) {
		if (!node) return;

		if (getenv("SH42_DEBUG_AST")) node_dump(node);
		execute_node(node);
	}

	// Analiza y ejecuta las órdenes de una en una, como bash: un alias definido en una línea vale
	// desde la siguiente, y un error de sintaxis deja ejecutadas las órdenes anteriores
	static void run_commands(t_parser *parser) {
		while (!shell.exit) {
			t_node			*node = NULL;
			t_parse_status	status = parser_next(parser, &node);

			if (status == PARSE_ERROR)	shell.exit_code = 2;
			if (status != PARSE_OK)		return;
			run_node(node);
		}
	}

#pragma endregion

#pragma region "No Interactive"

	// -c, eval, un script o stdin
	int no_interactive_input(char *value) {
		t_string_source	string_source = { value, 0 };
		int				fd = STDIN_FILENO;
		t_input_source		source = SOURCE_STDIN;
		const char		*filename = NULL;
		t_read_line		read_line = read_fd_line;
		void			*context = &fd;

		if (shell.is_eval)					source = SOURCE_EVAL;
		else if (shell.mode == MD_ARGUMENT)	source = SOURCE_ARGUMENT;
		else if (shell.mode == MD_FILE)		source = SOURCE_FILE;
		shell.is_eval = 0;

		if (source == SOURCE_EVAL || source == SOURCE_ARGUMENT) {
			if (!value) return (1);
			read_line = read_string_line;
			context = &string_source;
		}
		if (source == SOURCE_FILE) {
			if (!value || (fd = open(value, O_RDONLY)) == -1) return (1);
			filename = value;
		}

		t_parser parser;
		parser_init(&parser, read_line(context), read_line, context, source, filename);

		if (getenv("SH42_DEBUG_TOKENS"))	shell.exit_code = parser_dump_tokens(&parser);
		else								run_commands(&parser);

		parser_free(&parser);
		if (source == SOURCE_FILE) close(fd);
		return (0);
	}

#pragma endregion

#pragma region "Interactive"

	int interactive_input() {
		prompt_set(PS1, NULL);
		char *input = readinput(prompt_PS1);
		if (!input)					return (1);
		if (ft_isspace_s(input))	return (free(input), 0);

		t_text full_input = {0};
		text_append(&full_input, input, strlen(input));

		t_parser		parser;
		t_node			*node = NULL;
		parser_init(&parser, with_newline(input), read_interactive_line, &full_input, SOURCE_INTERACTIVE, NULL);
		t_parse_status	status = parser_next(&parser, &node);

		// Como en bash, la orden entra en el historial al terminar de leerla, antes de ejecutarla
		char *full = text_take(&full_input);
		history_add(full, 0);
		free(full);

		// Un pegado con varias líneas trae varias órdenes: se ejecutan todas, de una en una,
		// sin pedir más líneas mientras quede texto
		while (status == PARSE_OK) {
			run_node(node);
			if (shell.exit || !parser_has_input(&parser)) break;
			status = parser_next(&parser, &node);
		}
		if (status == PARSE_ERROR) shell.exit_code = 2;
		parser_free(&parser);

		return (0);
	}

#pragma endregion
