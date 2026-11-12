#pragma region "Includes"

	#include "expansion/expansion.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <ctype.h>
	#include <stdlib.h>
	#include <string.h>
	#include <unistd.h>

#pragma endregion

// Tilde, como en bash:
//	~			$HOME, o el directorio del usuario si HOME no está definida
//	~usuario	el directorio de ese usuario
//	~+ y ~-		$PWD y $OLDPWD
//	~N, ~+N		la entrada N de la pila de directorios (dirs -v), y ~-N contando desde el final
// Lo que no se puede expandir se queda como está

#pragma region "Directory Stack"

	// La entrada index de dirs -v: la 0 es el directorio actual y después la pila
	static const char *stack_entry(long index) {
		if (index == 0) return (shell.dirs.cwd);

		t_dir_stack *entry = shell.dirs.stack;
		while (entry && --index > 0) entry = entry->next;
		if (!entry || index) return (NULL);
		return (entry->path);
	}

	static char *tilde_stack(const char *prefix, size_t len) {
		int		from_end = (prefix[0] == '-');
		size_t	start = (prefix[0] == '+' || prefix[0] == '-');

		if (start == len || len - start > 9) return (NULL);
		for (size_t i = start; i < len; ++i)
			if (!isdigit((unsigned char)prefix[i])) return (NULL);

		long index = atol(prefix + start);
		if (from_end) index = dirs_length() - index;
		if (index < 0) return (NULL);

		const char *path = stack_entry(index);
		if (!path) return (NULL);
		return (lex_strdup(path));
	}

#pragma endregion

#pragma region "Home"

	static char *tilde_home(void) {
		const char *home = variable_scalar_get(shell.env, "HOME");
		if (home) return (lex_strdup(home));

		// De /etc/passwd y no con getpwuid: con un usuario que no está en el fichero, NSS carga
		// módulos (systemd) con dlopen que se quedan en memoria hasta el final
		char *passwd_home = get_home_by_id(getuid());
		if (!passwd_home) return (NULL);
		char *copy = lex_strdup(passwd_home);
		free(passwd_home);
		return (copy);
	}

#pragma endregion

#pragma region "Value"

	// El valor del prefijo que sigue a la tilde, o NULL si no se expande
	char *tilde_value(const char *prefix, size_t len) {
		if (!len) return (tilde_home());

		if (len == 1 && (prefix[0] == '+' || prefix[0] == '-')) {
			const char *name = "OLDPWD";
			if (prefix[0] == '+') name = "PWD";

			const char *value = variable_scalar_get(shell.env, name);
			if (!value) return (NULL);
			return (lex_strdup(value));
		}

		if (isdigit((unsigned char)prefix[0]) || prefix[0] == '+' || prefix[0] == '-') return (tilde_stack(prefix, len));

		char *name = strndup(prefix, len);
		if (!name) return (NULL);
		char *passwd_home = get_home_by_name(name);
		free(name);
		if (!passwd_home) return (NULL);
		char *copy = lex_strdup(passwd_home);
		free(passwd_home);
		return (copy);
	}

#pragma endregion
