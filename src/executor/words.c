#pragma region "Includes"

	#include "executor/executor.h"
	#include "internal/shell.h"
	#include "internal/trap.h"
	#include "utils/utils.h"

	#include <string.h>

#pragma endregion

// El texto de las órdenes tal como se escribieron, para los mensajes. Las expansiones están en
// src/expansion/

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

#pragma region "Bash Command"

	// BASH_COMMAND: la orden que se ejecuta o va a ejecutarse, con el texto de print_cmd. Dentro
	// de una trampa no cambia: sigue siendo la que la disparó, como en bash. Se queda con text
	void bash_command_set(char *text) {
		if (!text) return;
		if (trap_running()) return (free(text));

		free(shell.bash_command);
		shell.bash_command = text;
	}

	// (( expresión )) con la expresión sin los blancos de los extremos; las partes de un for (( ))
	// van sin espacios, como en bash
	char *arith_command_text(const char *expression, int spaced) {
		if (!expression) expression = "";
		while (*expression == ' ' || *expression == '\t') expression++;
		size_t len = strlen(expression);
		while (len && (expression[len - 1] == ' ' || expression[len - 1] == '\t')) len--;

		char *trimmed = ft_strndup(expression, len);
		if (!trimmed) return (NULL);
		if (spaced) return (ft_strjoin_sep("(( ", trimmed, " ))", J_FREE_VAL_2));
		return (ft_strjoin_sep("((", trimmed, "))", J_FREE_VAL_2));
	}

#pragma endregion
