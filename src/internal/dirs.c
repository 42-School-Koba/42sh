#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "parser/lexer.h"

#pragma endregion

#pragma region "Add"

	int dirs_add(char *path) {
		shell.error = 0;
		if (!path) return (1);

		t_dir_stack *new_dir = malloc(sizeof(t_dir_stack));
		if (!new_dir) return (shell.error = E_NO_MEMORY, 1);

		new_dir->path = ft_strdup(path);
		if (!new_dir->path) return (free(new_dir), shell.error = E_NO_MEMORY, 1);
		new_dir->prev = NULL;
		new_dir->next = shell.dirs.stack;

		if (shell.dirs.stack) shell.dirs.stack->prev = new_dir;
		shell.dirs.stack = new_dir;

		return (0);
	}

#pragma endregion

#pragma region "Index"

	// Los índices son los de pushd_directory_list de bash: 0 es el fondo y el más reciente, el
	// que va detrás del directorio actual, es dirs_length() - 1. La lista empieza por el más
	// reciente
	static t_dir_stack *dirs_node(int index) {
		t_dir_stack	*current = shell.dirs.stack;
		int			steps = dirs_length() - 1 - index;

		if (index < 0 || steps < 0) return (NULL);
		for (; current && steps > 0; --steps) current = current->next;
		return (current);
	}

	const char *dirs_get(int index) {
		t_dir_stack *node = dirs_node(index);

		if (!node) return (NULL);
		return (node->path);
	}

	// Cambia el elemento por path, que pasa a ser de la pila
	void dirs_set(int index, char *path) {
		t_dir_stack *node = dirs_node(index);

		if (!node) return (free(path));
		free(node->path);
		node->path = path;
	}

	// Quita el elemento y devuelve su ruta, que pasa a ser de quien llama
	char *dirs_take(int index) {
		t_dir_stack *node = dirs_node(index);
		if (!node) return (NULL);

		if (node->prev)	node->prev->next = node->next;
		else			shell.dirs.stack = node->next;
		if (node->next) node->next->prev = node->prev;

		char *path = node->path;
		free(node);
		return (path);
	}

	// DIRSTACK[index]=value, como set_dirstack_element de bash: cambia un directorio que ya está
	// en la pila. El 0, que es el actual, y los que no existen no cambian nada
	void dirs_assign_element(long index, const char *value) {
		int count = dirs_length();

		if (index <= 0 || index > count) return;
		dirs_set(count - (int)index, ft_strdup(value));
	}

	// Mete path en el fondo, el índice 0. path pasa a ser de la pila
	void dirs_add_bottom(char *path) {
		t_dir_stack *node = malloc(sizeof(t_dir_stack));

		node->path = path;
		node->next = NULL;
		node->prev = NULL;
		t_dir_stack *last = shell.dirs.stack;
		while (last && last->next) last = last->next;
		if (last) {
			last->next = node;
			node->prev = last;
		} else shell.dirs.stack = node;
	}

#pragma endregion

#pragma region "Clear"

	void dirs_clear() {
		while (shell.dirs.stack) {
			t_dir_stack *current = shell.dirs.stack;
			shell.dirs.stack = shell.dirs.stack->next;
			free(current->path);
			free(current);
		}
	}

#pragma endregion

#pragma region "Arguments"

	// Como legal_number de bash: un entero, con blancos alrededor y signo
	int dirs_legal_number(const char *text, long *number) {
		char *end = NULL;

		errno = 0;
		*number = strtol(text, &end, 10);
		if (end == text || errno == ERANGE) return (0);
		while (*end == ' ' || *end == '\t' || *end == '\n') end++;
		return (!*end);
	}

#pragma endregion

#pragma region "Print"

	// Como polite_directory_format de bash: HOME al principio se escribe ~, si HOME tiene más de
	// un carácter
	static void dirs_append(t_text *out, const char *path, int longform) {
		const char	*home = variable_scalar_get(shell.env, "HOME");
		size_t		len = ft_strlen(home);

		if (!path) return;

		if (!longform && len > 1 && !strncmp(home, path, len) && (!path[len] || path[len] == '/')) {
			text_append_char(out, '~');
			path += len;
		}
		text_append(out, path, strlen(path));
	}

	// La salida de dirs de bash. index_flag: 0 toda la pila, 1 o 2 un elemento (desired, contado
	// desde el fondo, o 0 con index_flag 1 para el directorio actual). vflag: 1 uno por línea, 2
	// numerados. longform: sin ~
	void dirs_print(int index_flag, int desired, int vflag, int longform) {
		t_text	out = {0};
		int		count = dirs_length();
		char	number[32];

		if (!index_flag || (index_flag == 1 && desired == 0)) {
			const char *cwd = shell.dirs.cwd;
			if (!cwd) cwd = "<no current directory>";
			if (vflag & 2) text_append(&out, " 0  ", 4);
			dirs_append(&out, cwd, longform);
			if (index_flag) {
				text_append_char(&out, '\n');
				print(STDOUT_FILENO, out.value, P_RESET_PRINT);
				text_free(&out);
				return;
			}
		}

		if (index_flag) {
			if (vflag & 2) text_append(&out, number, (size_t)snprintf(number, sizeof(number), "%2d  ", count - desired));
			dirs_append(&out, dirs_get(desired), longform);
		} else {
			for (int i = count - 1; i >= 0; --i) {
				if (vflag >= 2)			text_append(&out, number, (size_t)snprintf(number, sizeof(number), "\n%2d  ", count - i));
				else if (vflag & 1)		text_append_char(&out, '\n');
				else					text_append_char(&out, ' ');
				dirs_append(&out, dirs_get(i), longform);
			}
		}
		text_append_char(&out, '\n');
		print(STDOUT_FILENO, out.value, P_RESET_PRINT);
		text_free(&out);
	}

	int dirs_length() {
		t_dir_stack *current = shell.dirs.stack;
		int count = 0;

		while (current) {
			count++;
			current = current->next;
		}

		return (count);
	}

#pragma endregion
