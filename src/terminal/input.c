// Sintax tests
//
//	alias echo=date c=lala d=lolo b='lele ' f=lili g=h h='j b d ' j='h'
//	c ; d ; (g) d d | f $(( (b) $(echo `b g` $((b * 3)) ) + $(b b 3 | wc -l) )) || d

#pragma region "Includes"

	#include "terminal/terminal.h"
	#include "terminal/readinput/history.h"
	#include "terminal/readinput/prompt.h"
	#include "terminal/readinput/readinput.h"
	#include "parser/parser.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

#pragma endregion

#pragma region "Variables"

	static int fd;

#pragma endregion

#pragma region "More Input"

	static char *more_input() {
		char *input = NULL;

		if (shell.mode == MD_INTERACTIVE && !shell.is_eval) {
			input = readinput(prompt_PS2);
		} else {
			input = get_next_line(fd);
			if (shell.options.histexpand) expand_history(&input, 0);
		}

		if (terminal.signal == 2) {
			free(input);
			return (NULL);
		}

		return (input);
	}

#pragma endregion

#pragma region "No Interactive"

	int no_interactive_input(char *value) {
		char *filename = NULL;
		fd = STDIN_FILENO;

		if (shell.mode == MD_FILE) {
			if (value) fd = open(value, O_RDONLY);
			if (!value || fd == -1) {
				// error
				shell.is_eval = 0;
				return (1);
			}
			filename = value;
		}

		if (shell.mode == MD_ARGUMENT || shell.is_eval) {
			int fd_pipe[2];
			if (!value || pipe(fd_pipe) == -1) {
				// error
				shell.is_eval = 0;
				return (1);
			}
			fd = fd_pipe[0];
			write(fd_pipe[1], value, ft_strlen(value));
			close(fd_pipe[1]);
		}

		char *input = get_next_line(fd);
		if (!input) {
			// error
			if (shell.mode != MD_STDIN) close(fd);
			shell.is_eval = 0;
			return (1);
		}

		if (shell.options.histexpand) expand_history(&input, 0);

		shell.ast = parse(input, more_input, 0, filename, 1);
		if (shell.mode != MD_STDIN) close(fd);

		if (getenv("SH42_DEBUG_AST")) {
			ast_print(shell.ast);
			printf("\n");
		}

		shell.is_eval = 0;
		return (0);
	}

#pragma endregion

#pragma region "Interactive"

	int interactive_input() {
		char *input = NULL;

		prompt_set(PS1, NULL);
		input = readinput(prompt_PS1);
		if (!input)							return(1);
		if (ft_isspace_s(input))			return(free(input), 0);

		shell.ast = parse(input, more_input, 1, NULL, 1);

		// ast_print(shell.ast);
		// printf("\n");

		return (0);
	}

#pragma endregion
