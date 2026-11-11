#pragma region "Includes"

	#include "executor/executor.h"
	#include "internal/shell.h"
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
