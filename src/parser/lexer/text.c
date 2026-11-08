#pragma region "Includes"

	#include "parser/lexer.h"
	#include "internal/error.h"

	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Alloc"

	// Reserva memoria o termina el shell, como el xmalloc de bash. Así ningún camino
	// del lexer tiene que tratar un NULL a medias
	void *lex_alloc(size_t size) {
		void *memory = malloc(size);
		if (!memory) exit_error(E_NO_MEMORY, 1, "42sh", NULL, EE_FREE_NONE, EE_EXIT);

		return (memory);
	}

	char *lex_strdup(const char *value) {
		size_t	len = strlen(value);
		char	*copy = lex_alloc(len + 1);

		memcpy(copy, value, len + 1);
		return (copy);
	}

#pragma endregion

#pragma region "Text"

	#pragma region "Reserve"

		static void text_reserve(t_text *text, size_t extra) {
			if (text->len + extra + 1 <= text->capacity) return;

			size_t capacity = text->capacity;
			if (!capacity) capacity = 32;
			while (text->len + extra + 1 > capacity) capacity *= 2;

			char *value = lex_alloc(capacity);
			if (text->value) memcpy(value, text->value, text->len);
			value[text->len] = '\0';
			free(text->value);
			text->value = value;
			text->capacity = capacity;
		}

	#pragma endregion

	#pragma region "Append"

		void text_append_char(t_text *text, char c) {
			text_reserve(text, 1);
			text->value[text->len++] = c;
			text->value[text->len] = '\0';
		}

		void text_append(t_text *text, const char *value, size_t len) {
			if (!len) return;

			text_reserve(text, len);
			memcpy(text->value + text->len, value, len);
			text->len += len;
			text->value[text->len] = '\0';
		}

	#pragma endregion

	#pragma region "Take"

		// Devuelve el contenido, siempre terminado en '\0', y deja el texto vacío
		char *text_take(t_text *text) {
			text_reserve(text, 0);

			char *value = text->value;
			text->value = NULL;
			text->len = 0;
			text->capacity = 0;

			return (value);
		}

	#pragma endregion

	#pragma region "Free"

		void text_free(t_text *text) {
			free(text->value);
			text->value = NULL;
			text->len = 0;
			text->capacity = 0;
		}

	#pragma endregion

#pragma endregion
