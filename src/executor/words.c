#pragma region "Includes"

	#include "executor/executor.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <ctype.h>
	#include <stdio.h>
	#include <string.h>

#pragma endregion

// Palabras provisionales hasta las expansiones de la etapa 6. Los literales llegan sin comillas,
// los parámetros simples ($nombre, ${nombre} y los especiales) se sustituyen sin dividir en
// palabras, y el resto de expansiones quedan como están escritas

#pragma region "Parameters"

	#pragma region "Flags"

		// $-: las opciones de una letra activas, en el orden de bash, y c o s según la entrada
		static void parameter_flags(t_text *out) {
			const char *letters = "abefhikmnptuvxBCEHPT";

			for (size_t i = 0; letters[i]; ++i) {
				int active = option_get_char(letters[i]) > 0;
				if (letters[i] == 'i') active = (shell.mode == MD_INTERACTIVE);
				if (active) text_append_char(out, letters[i]);
			}
			if (shell.mode == MD_ARGUMENT)	text_append_char(out, 'c');
			if (shell.mode == MD_STDIN)		text_append_char(out, 's');
		}

	#pragma endregion

	#pragma region "Positional"

		// $@ y $*, unidos con espacios porque todavía no hay división en palabras
		static void parameter_all(t_text *out) {
			for (int i = 0; i < shell.env->argc; ++i) {
				if (i) text_append_char(out, ' ');
				text_append(out, shell.env->argv[i], strlen(shell.env->argv[i]));
			}
		}

	#pragma endregion

	#pragma region "Is Simple"

		// Un nombre de variable, un número o un parámetro especial de un carácter
		static int is_simple_parameter(const char *name, size_t len) {
			if (!len) return (0);
			if (len == 1 && strchr("?$#!-@*", name[0])) return (1);

			int digits = 1;
			for (size_t i = 0; i < len; ++i)
				if (name[i] < '0' || name[i] > '9') digits = 0;
			if (digits) return (1);

			if (!isalpha((unsigned char)name[0]) && name[0] != '_') return (0);
			for (size_t i = 1; i < len; ++i)
				if (!isalnum((unsigned char)name[i]) && name[i] != '_') return (0);
			return (1);
		}

	#pragma endregion

	#pragma region "Value"

		static void parameter_value(t_text *out, const char *name) {
			char number[32];

			if (!strcmp(name, "?"))			snprintf(number, sizeof(number), "%d", shell.exit_code);
			else if (!strcmp(name, "$"))	snprintf(number, sizeof(number), "%d", shell.pid);
			else if (!strcmp(name, "#"))	snprintf(number, sizeof(number), "%d", shell.env->argc);
			else if (!strcmp(name, "-"))	return (parameter_flags(out));
			else if (!strcmp(name, "@") || !strcmp(name, "*")) return (parameter_all(out));
			else if (!strcmp(name, "!")) {
				if (!shell.last_background) return;
				snprintf(number, sizeof(number), "%d", shell.last_background);
			}
			else if (isdigit((unsigned char)name[0])) {
				long position = atol(name);
				const char *value = NULL;

				if (position == 0)							value = shell.env->argv0;
				else if (position <= shell.env->argc)		value = shell.env->argv[position - 1];
				if (value) text_append(out, value, strlen(value));
				return;
			} else {
				// Un array sin índice es su elemento 0, como $PIPESTATUS
				const char *value = variable_scalar_get(shell.env, name);
				if (!value) value = variable_array_get(shell.env, name, 0);
				if (value) text_append(out, value, strlen(value));
				return;
			}

			text_append(out, number, strlen(number));
		}

	#pragma endregion

	#pragma region "Expand"

		// Devuelve 1 si se ha sustituido
		static int expand_parameter(t_text *out, const t_part *part) {
			if (!is_simple_parameter(part->value, part->len)) return (0);

			char *name = ft_strndup(part->value, part->len);
			if (!name) return (0);
			parameter_value(out, name);
			free(name);

			return (1);
		}

	#pragma endregion

#pragma endregion

#pragma region "Word"

	#pragma region "Append Written"

		static void append_written(t_text *out, const char *open, const t_part *part, const char *close) {
			text_append(out, open, strlen(open));
			text_append(out, part->value, part->len);
			text_append(out, close, strlen(close));
		}

	#pragma endregion

	#pragma region "Expand"

		// Devuelve el texto de la palabra. expanded indica si hay alguna expansión sustituida
		static char *word_expand(const t_word *word, int *expanded) {
			t_text out = {0};

			*expanded = 0;
			for (const t_part *part = word->parts; part; part = part->next) {
				switch (part->type) {
					case PART_LITERAL:		text_append(&out, part->value, part->len);		break;
					case PART_PARAMETER:
						if (expand_parameter(&out, part))	*expanded = 1;
						else								append_written(&out, "$", part, "");
						break;
					case PART_BRACE:
						if (expand_parameter(&out, part))	*expanded = 1;
						else								append_written(&out, "${", part, "}");
						break;
					case PART_COMMAND:		append_written(&out, "$(", part, ")");			break;
					case PART_BACKTICK:		append_written(&out, "`", part, "`");			break;
					case PART_ARITHMETIC:	append_written(&out, "$((", part, "))");		break;
					case PART_PROCESS_IN:	append_written(&out, "<(", part, ")");			break;
					case PART_PROCESS_OUT:	append_written(&out, ">(", part, ")");			break;
				}
			}

			return (text_take(&out));
		}

	#pragma endregion

	#pragma region "To String"

		char *word_to_string(const t_word *word) {
			int expanded = 0;

			return (word_expand(word, &expanded));
		}

	#pragma endregion

	#pragma region "Redirection"

		// La palabra de una redirección. Sin comillas, si sus expansiones la dejan vacía es una
		// redirección ambigua, como en bash: con a vacía, `> $a` da `$a: ambiguous redirect`.
		// La división en palabras de la etapa 6 añadirá el caso de varias palabras
		char *word_to_target(const t_word *word, int *ambiguous) {
			int		expanded = 0;
			char	*text = word_expand(word, &expanded);

			*ambiguous = (text && !*text && expanded && !(word->flags & TOKEN_FLAG_QUOTED));
			return (text);
		}

	#pragma endregion

#pragma endregion

#pragma region "Argv"

	// Una palabra sin comillas que se queda vacía al sustituir sus parámetros desaparece, como
	// en bash: con a vacía, `$a ls` ejecuta ls
	char **words_to_argv(const t_word *words, int *argc) {
		int count = 0;
		for (const t_word *word = words; word; word = word->next) count++;

		char **argv = calloc(count + 1, sizeof(char *));
		if (!argv) return (*argc = 0, NULL);

		int i = 0;
		for (const t_word *word = words; word; word = word->next) {
			int		expanded = 0;
			char	*text = word_expand(word, &expanded);

			if (!*text && expanded && !(word->flags & TOKEN_FLAG_QUOTED)) {
				free(text);
				continue;
			}
			argv[i++] = text;
		}
		argv[i] = NULL;

		*argc = i;
		return (argv);
	}

#pragma endregion

#pragma region "Command Text"

	// El texto de un comando simple para los mensajes, como el de una muerte por señal:
	// las asignaciones y las palabras tal como se escribieron, separadas por un espacio
	char *command_text(const t_node *simple) {
		t_text out = {0};

		for (const t_word *word = simple->simple.assigns; word; word = word->next) {
			if (out.len) text_append_char(&out, ' ');
			text_append(&out, word->text, strlen(word->text));
		}
		for (const t_word *word = simple->simple.words; word; word = word->next) {
			if (out.len) text_append_char(&out, ' ');
			text_append(&out, word->text, strlen(word->text));
		}

		return (text_take(&out));
	}

#pragma endregion

#pragma region "Node Text"

	static void node_text_append(t_text *out, const t_node *node);

	static void append_string(t_text *out, const char *value) {
		text_append(out, value, strlen(value));
	}

	static void list_text(t_text *out, const t_node *node) {
		for (const t_list_item *item = node->list.items; item; item = item->next) {
			node_text_append(out, item->node);
			if (item->background)	append_string(out, (item->next) ? " & " : " &");
			else if (item->next)	append_string(out, "; ");
		}
	}

	static void pipeline_text(t_text *out, const t_node *node) {
		if (node->pipeline.timed)	append_string(out, (node->pipeline.posix) ? "time -p " : "time ");
		if (node->pipeline.negate)	append_string(out, "! ");

		for (const t_pipe_item *item = node->pipeline.commands; item; item = item->next) {
			node_text_append(out, item->command);
			if (item->next) append_string(out, (item->pipe_stderr) ? " |& " : " | ");
		}
	}

	// Los compuestos que aún no se ejecutan solo dan su palabra reservada
	static const char *compound_name(t_node_type type) {
		switch (type) {
			case NODE_IF:			return ("if");
			case NODE_WHILE:		return ("while");
			case NODE_UNTIL:		return ("until");
			case NODE_FOR:			return ("for");
			case NODE_SELECT:		return ("select");
			case NODE_CASE:			return ("case");
			case NODE_FUNCTION:		return ("function");
			case NODE_ARITH:		return ("((");
			case NODE_ARITH_FOR:	return ("for ((");
			case NODE_CONDITIONAL:	return ("[[");
			case NODE_COPROC:		return ("coproc");
			default:				return ("");
		}
	}

	static void node_text_append(t_text *out, const t_node *node) {
		if (!node) return;

		switch (node->type) {
			case NODE_SIMPLE: {
				char *simple = command_text(node);
				if (simple) append_string(out, simple);
				free(simple);
				break;
			}
			case NODE_LIST:		list_text(out, node);									break;
			case NODE_PIPELINE:	pipeline_text(out, node);								break;
			case NODE_AND:
			case NODE_OR:
				node_text_append(out, node->binary.left);
				append_string(out, (node->type == NODE_AND) ? " && " : " || ");
				node_text_append(out, node->binary.right);
				break;
			case NODE_SUBSHELL:
				append_string(out, "( ");
				node_text_append(out, node->compound.body);
				append_string(out, " )");
				break;
			case NODE_GROUP:
				append_string(out, "{ ");
				node_text_append(out, node->compound.body);
				append_string(out, "; }");
				break;
			default:			append_string(out, compound_name(node->type));			break;
		}
	}

	// El texto de cualquier orden para los mensajes, como make_command_string de bash: los
	// comandos simples tal como se escribieron y la estructura con los separadores de bash
	char *node_text(const t_node *node) {
		t_text out = {0};

		node_text_append(&out, node);
		if (!out.len) text_append(&out, "", 0);
		return (text_take(&out));
	}

#pragma endregion
