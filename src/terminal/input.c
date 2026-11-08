#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "terminal/readinput/history.h"
	#include "terminal/readinput/prompt.h"
	#include "terminal/readinput/readinput.h"
	#include "parser/parser.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

#pragma endregion

#pragma region "Sources"

	// El lexer pide las líneas de una en una, cuando las necesita. Cada una conserva su '\n',
	// salvo la última de una cadena o de un fichero que no lo tenga

	static const char	*g_string;			// -c y eval
	static size_t		g_offset;
	static int			g_fd = -1;			// scripts y stdin
	static t_text		g_full_input;		// texto completo de la orden en modo interactivo

	#pragma region "String"

		static char *read_string_line(void) {
			if (!g_string || !g_string[g_offset]) return (NULL);

			const char	*start = g_string + g_offset;
			const char	*newline = strchr(start, '\n');
			size_t		len = strlen(start);

			if (newline) len = (size_t)(newline - start) + 1;
			char *line = lex_alloc(len + 1);

			memcpy(line, start, len);
			line[len] = '\0';
			g_offset += len;

			return (line);
		}

	#pragma endregion

	#pragma region "File"

		static char *read_fd_line(void) {
			char *line = get_next_line(g_fd);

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

		static char *read_interactive_line(void) {
			char *input = readinput(prompt_PS2);

			if (terminal.signal == 2) {
				free(input);
				return (NULL);
			}
			if (!input) return (NULL);

			text_append_char(&g_full_input, '\n');
			text_append(&g_full_input, input, strlen(input));
			return (with_newline(input));
		}

	#pragma endregion

#pragma endregion

#pragma region "No Interactive"

	// -c, eval, un script o stdin. Se lee la entrada entera, como hacía el parser anterior
	int no_interactive_input(char *value) {
		const char	*filename = NULL;
		t_read_line	read_line = read_fd_line;
		int			from_file = 0;

		if (shell.mode == MD_ARGUMENT || shell.is_eval) {
			if (!value) {
				shell.is_eval = 0;
				return (1);
			}
			g_string = value;
			g_offset = 0;
			read_line = read_string_line;
		} else if (shell.mode == MD_FILE) {
			if (!value || (g_fd = open(value, O_RDONLY)) == -1) {
				shell.is_eval = 0;
				return (1);
			}
			filename = value;
			from_file = 1;
		} else {
			g_fd = STDIN_FILENO;
		}

		char *first_line = read_line();
		if (getenv("SH42_DEBUG_TOKENS")) {
			int result = parse_dump_tokens(first_line, read_line, 0, filename, 1);
			if (result) shell.exit_code = result;
		} else if (first_line) {
			shell.ast = parse(first_line, read_line, 0, filename, 1);
			if (getenv("SH42_DEBUG_AST")) ast_print(shell.ast);
		}

		if (from_file) close(g_fd);
		g_fd = -1;
		g_string = NULL;
		terminal.input = ft_strdup("");
		shell.is_eval = 0;
		return (0);
	}

#pragma endregion

#pragma region "Interactive"

	int interactive_input() {
		prompt_set(PS1, NULL);
		char *input = readinput(prompt_PS1);
		if (!input)					return (1);
		if (ft_isspace_s(input))	return (free(input), 0);

		text_append(&g_full_input, input, strlen(input));
		shell.ast = parse(with_newline(input), read_interactive_line, 1, NULL, 1);

		char *full_input = text_take(&g_full_input);
		history_add(full_input, 0);
		terminal.input = full_input;

		return (0);
	}

#pragma endregion
