#pragma region "Includes"

	#include "executor/executor.h"
	#include "internal/builtin.h"
	#include "internal/error.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <stdio.h>
	#include <string.h>

#pragma endregion

// Adaptador temporal hasta que exista el ejecutor: de cada orden solo se ejecuta el primer
// comando simple, convertido en argv sin expandir nada, y solo si es un builtin

#pragma region "First Simple Command"

	static const t_node *first_simple(const t_node *node) {
		if (!node) return (NULL);

		switch (node->type) {
			case NODE_SIMPLE:		return (node);
			case NODE_LIST:			return (first_simple(node->list.items->node));
			case NODE_AND:
			case NODE_OR:			return (first_simple(node->binary.left));
			case NODE_PIPELINE:		if (!node->pipeline.commands) return (NULL);
									return (first_simple(node->pipeline.commands->command));
			case NODE_SUBSHELL:
			case NODE_GROUP:		return (first_simple(node->compound.body));
			default:				return (NULL);
		}
	}

#pragma endregion

#pragma region "Word To String"

	static void append_wrapped(t_text *out, const char *open, const t_part *part, const char *close) {
		text_append(out, open, strlen(open));
		text_append(out, part->value, part->len);
		text_append(out, close, strlen(close));
	}

	// Quita las comillas y deja las expansiones como están escritas
	static char *word_to_string(const t_word *word) {
		t_text out = {0};

		for (const t_part *part = word->parts; part; part = part->next) {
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

#pragma region "Argv"

	static char **build_argv(const t_node *simple, int *argc) {
		int count = 0;
		for (const t_word *word = simple->simple.words; word; word = word->next) count++;

		char **argv = lex_alloc((count + 1) * sizeof(char *));
		int i = 0;
		for (const t_word *word = simple->simple.words; word; word = word->next) argv[i++] = word_to_string(word);
		argv[count] = NULL;

		*argc = count;
		return (argv);
	}

#pragma endregion

#pragma region "Assignments"

	// Una orden sin comando, como abc=def, deja las variables en el shell. Sin expandir nada,
	// como el resto del adaptador. nombre+=valor añade al valor que hubiera
	static void assign_variables(const t_word *assigns) {
		shell.exit_code = 0;
		for (const t_word *word = assigns; word; word = word->next) {
			char	*text = word_to_string(word);
			char	*equal = strchr(text, '=');
			int		append = 0;

			if (!equal) {
				free(text);
				continue;
			}
			*equal = '\0';
			if (equal > text && equal[-1] == '+') {
				equal[-1] = '\0';
				append = 1;
			}
			if (variable_scalar_set(shell.env, text, equal + 1, append, 0, 0)) shell.exit_code = 1;
			free(text);
		}
	}

#pragma endregion

#pragma region "Execute"

	void execute_node(const t_node *node) {
		const t_node *simple = first_simple(node);
		if (!simple) return;
		if (!simple->simple.words) {
			assign_variables(simple->simple.assigns);
			return;
		}

		int		argc = 0;
		char	**argv = build_argv(simple, &argc);

		// Sin expansiones, "$?" a solas es la única forma de ver el código de salida
		if (argc == 1 && !strcmp(argv[0], "$?")) {
			printf("%d\n", shell.exit_code % 256);
			fflush(stdout);
			array_free(argv);
			return;
		}

		if (!builtin_exec(argc, argv)) {
			char *resolved_path = resolve_path(argv[0]);
			if (shell.options.autocd && is_directory(resolved_path)) {
				print(STDOUT_FILENO, ft_strjoin_sep("cd -- ", argv[0], "\n", J_FREE_NONE), P_FREE_RESET_PRINT);
				char *cd_argv[4] = {"cd", "--", argv[0], NULL};
				if (!builtin_exec(3, cd_argv)) shell.exit_code = exit_error(E_CMD_NOT_FOUND, 127, cd_argv[0], NULL, EE_FREE_NONE, EE_RETURN);
			} else {
				shell.exit_code = exit_error(E_CMD_NOT_FOUND, 127, argv[0], NULL, EE_FREE_NONE, EE_RETURN);
			}
			free(resolved_path);
		}

		array_free(argv);
	}

#pragma endregion
