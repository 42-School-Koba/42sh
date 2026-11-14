// Toda la memoria que pide el shell pasa por aquí: el enlazador cambia malloc, calloc,
// realloc, strdup y strndup por estas funciones (--wrap, en el Makefile). Si no hay memoria,
// avisan y terminan el shell con 2, como el xmalloc de bash. Así ningún camino tiene que
// tratar un NULL, y uno que no lo trata no se cae: con unos miles de sitios que reservan,
// un solo NULL sin mirar es un SIGSEGV. Lo que reserva glibc por dentro no pasa por aquí

#pragma region "Includes"

	#include "parser/parser.h"

	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>
	#include <unistd.h>

#pragma endregion

#pragma region "Real"

	void	*__real_malloc(size_t size);
	void	*__real_calloc(size_t count, size_t size);
	void	*__real_realloc(void *memory, size_t size);
	char	*__real_strdup(const char *string);
	char	*__real_strndup(const char *string, size_t size);

	void	*__wrap_malloc(size_t size);
	void	*__wrap_calloc(size_t count, size_t size);
	void	*__wrap_realloc(void *memory, size_t size);
	char	*__wrap_strdup(const char *string);
	char	*__wrap_strndup(const char *string, size_t size);

#pragma endregion

#pragma region "Out Of Memory"

	// El mensaje de bash, con el prefijo de los errores del sistema, y fuera. Sin liberar nada
	// ni ejecutar la trampa EXIT, como bash: el fallo puede llegar a mitad de cualquier cosa, y
	// liberar estructuras a medio hacer sería peor. El mensaje no reserva memoria
	static void out_of_memory(const char *function, size_t size) __attribute__((noreturn));
	static void out_of_memory(const char *function, size_t size) {
		static int	failing;
		char		prefix[4096];
		char		message[4352];

		if (!failing) {
			failing = 1;
			parser_runtime_name(prefix, sizeof(prefix));
			int len = snprintf(message, sizeof(message), "%s: %s: cannot allocate %zu bytes\n", prefix, function, size);
			if (len > (int)sizeof(message)) len = (int)sizeof(message);
			fflush(stdout);
			if (len > 0 && write(STDERR_FILENO, message, (size_t)len) < 0) {}
		}
		_exit(2);
	}

#pragma endregion

#pragma region "Wrappers"

	void *__wrap_malloc(size_t size) {
		void *memory = __real_malloc(size);
		if (!memory && size) out_of_memory("xmalloc", size);
		return (memory);
	}

	void *__wrap_calloc(size_t count, size_t size) {
		void *memory = __real_calloc(count, size);
		if (!memory && count && size) out_of_memory("xmalloc", count * size);
		return (memory);
	}

	// realloc con tamaño 0 libera y puede devolver NULL sin que falte memoria
	void *__wrap_realloc(void *memory, size_t size) {
		void *grown = __real_realloc(memory, size);
		if (!grown && size) out_of_memory("xrealloc", size);
		return (grown);
	}

	char *__wrap_strdup(const char *string) {
		char *copy = __real_strdup(string);
		if (!copy) out_of_memory("xmalloc", strlen(string) + 1);
		return (copy);
	}

	char *__wrap_strndup(const char *string, size_t size) {
		char *copy = __real_strndup(string, size);
		if (!copy) out_of_memory("xmalloc", strnlen(string, size) + 1);
		return (copy);
	}

#pragma endregion
