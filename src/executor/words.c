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

#pragma region "Pattern"

	// Lo entrecomillado de un patrón es literal: se escapan sus caracteres especiales
	static void append_escaped(t_text *out, const char *value, size_t len) {
		for (size_t i = 0; i < len; ++i) {
			if (strchr("*?[]\\!@+()|", value[i])) text_append_char(out, '\\');
			text_append_char(out, value[i]);
		}
	}

	static void append_pattern(t_text *out, const t_part *part, const char *value, size_t len) {
		if (part->quote == QUOTE_NONE)	text_append(out, value, len);
		else							append_escaped(out, value, len);
	}

	// Un patrón de case para fnmatch (provisional hasta los patrones de la etapa 7): lo que va
	// sin comillas, también lo que sale de un parámetro, conserva *, ? y [...]
	char *word_to_pattern(const t_word *word) {
		t_text out = {0};

		for (const t_part *part = word->parts; part; part = part->next) {
			if (part->type == PART_LITERAL) {
				append_pattern(&out, part, part->value, part->len);
				continue;
			}

			t_text expanded = {0};
			int done = 0;
			if (part->type == PART_PARAMETER || part->type == PART_BRACE) done = expand_parameter(&expanded, part);
			if (!done) {
				const char *open = "";
				const char *close = "";
				switch (part->type) {
					case PART_PARAMETER:	open = "$";								break;
					case PART_BRACE:		open = "${";	close = "}";			break;
					case PART_COMMAND:		open = "$(";	close = ")";			break;
					case PART_BACKTICK:		open = "`";		close = "`";			break;
					case PART_ARITHMETIC:	open = "$((";	close = "))";			break;
					case PART_PROCESS_IN:	open = "<(";	close = ")";			break;
					case PART_PROCESS_OUT:	open = ">(";	close = ")";			break;
					default:														break;
				}
				append_written(&expanded, open, part, close);
			}
			char *value = text_take(&expanded);
			if (value) append_pattern(&out, part, value, strlen(value));
			free(value);
		}

		if (!out.len) text_append(&out, "", 0);
		return (text_take(&out));
	}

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
