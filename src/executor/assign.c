#pragma region "Includes"

	#include "executor/executor.h"
	#include "executor/assign.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Parse"

	// Separa nombre=valor, nombre+=valor y nombre[índice]=valor. Devuelve 1 si no es una asignación
	static int assignment_parse(char *text, t_assignment *assignment) {
		char *equal = strchr(text, '=');
		if (!equal || equal == text) return (1);

		memset(assignment, 0, sizeof(t_assignment));
		*equal = '\0';
		assignment->name = text;
		assignment->value = equal + 1;
		if (equal[-1] == '+') {
			equal[-1] = '\0';
			assignment->append = 1;
		}

		char *bracket = strchr(text, '[');
		if (bracket) {
			*bracket = '\0';
			assignment->subscript = bracket + 1;
			char *close = strrchr(assignment->subscript, ']');
			if (close) *close = '\0';
		}
		return (0);
	}

#pragma endregion

#pragma region "Error"

	// Como bash: el error de una variable de solo lectura se avisa con el nombre
	static int assignment_error(const char *name) {
		if (shell.error == E_VAR_READONLY)	error_print("%s: readonly variable", name);
		else if (shell.error == E_VAR_INVALID_TYPE) error_print("%s: cannot assign to an array", name);
		else if (shell.error == E_NO_MEMORY)	error_print("%s: memory allocation failed", name);
		return (1);
	}

#pragma endregion

#pragma region "Permanent"

	#pragma region "Array"

		// nombre=(a b c) y nombre=([2]=b): cada elemento en su índice, sin aritmética todavía
		static int assign_array(const t_word *word, const char *name, int append) {
			t_var *var = variable_get(shell.env, name, 1);
			if (var && (var->flags & VAR_READONLY)) return (shell.error = E_VAR_READONLY, 1);

			int index = 0;
			if (!append) variable_unset(shell.env, name, 1);
			else if (var && (var->flags & VAR_ARRAY)) {
				for (int i = 0; i < HASH_SIZE; ++i)
					for (t_var *element = var->data.array[i]; element; element = element->next)
						if (atoi(element->key) >= index) index = atoi(element->key) + 1;
			}

			for (const t_word *element = word->array; element; element = element->next) {
				char *text = word_to_string(element);
				char *value = text;

				if (text[0] == '[' && strstr(text, "]=")) {
					index = atoi(text + 1);
					value = strstr(text, "]=") + 2;
				}
				int failed = variable_array_set(shell.env, name, index++, value, 0, 0);
				free(text);
				if (failed) return (1);
			}
			return (0);
		}

	#pragma endregion

	#pragma region "Word"

		static int assign_word(const t_word *word) {
			char			*text = word_to_string(word);
			t_assignment	assignment;
			int				failed = 0;
			int				type = 0;

			if (shell.options.allexport) type = VAR_EXPORTED;
			if (assignment_parse(text, &assignment)) return (free(text), 0);

			shell.error = 0;
			if (word->flags & TOKEN_FLAG_ARRAY)	failed = assign_array(word, assignment.name, assignment.append);
			else if (assignment.subscript)		failed = variable_array_set(shell.env, assignment.name, atoi(assignment.subscript), assignment.value, assignment.append, 0);
			else								failed = variable_scalar_set(shell.env, assignment.name, assignment.value, assignment.append, type, 0);

			if (failed) assignment_error(assignment.name);
			free(text);
			return (failed);
		}

	#pragma endregion

	#pragma region "Permanent"

		// Una orden sin comando, o un builtin especial en modo POSIX: las variables se quedan en
		// el shell. Se para en la primera que falla. Devuelve 1 si alguna ha fallado
		int assign_permanent(const t_word *assigns) {
			for (const t_word *word = assigns; word; word = word->next)
				if (assign_word(word)) return (1);
			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Temporary"

	#pragma region "Free"

		void saved_free(t_saved_var *saved) {
			while (saved) {
				t_saved_var *next = saved->next;
				free(saved->name);
				free(saved->value);
				free(saved);
				saved = next;
			}
		}

	#pragma endregion

	#pragma region "Save"

		static t_saved_var *saved_new(const char *name, const t_var *var) {
			t_saved_var *saved = calloc(1, sizeof(t_saved_var));
			if (!saved) return (NULL);

			saved->name = ft_strdup(name);
			if (var) {
				saved->existed = 1;
				saved->flags = var->flags;
				if (var->data.scalar) saved->value = ft_strdup(var->data.scalar);
			}
			if (!saved->name || (var && var->data.scalar && !saved->value)) {
				saved_free(saved);
				return (NULL);
			}
			return (saved);
		}

	#pragma endregion

	#pragma region "Word"

		// Las variables de un array o con índice no se tocan: no hay entorno temporal para ellas
		static int assign_temporary_word(const t_word *word, t_saved_var **saved_list) {
			char			*text = word_to_string(word);
			t_assignment	assignment;

			if ((word->flags & TOKEN_FLAG_ARRAY) || assignment_parse(text, &assignment) || assignment.subscript) return (free(text), 0);

			shell.error = 0;
			t_var *var = variable_get(shell.env, assignment.name, 0);
			if (var && (var->flags & VAR_READONLY)) {
				shell.error = E_VAR_READONLY;
				assignment_error(assignment.name);
				return (free(text), 1);
			}
			if (var && (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE | VAR_REFERENCE))) return (free(text), 0);

			t_saved_var *saved = saved_new(assignment.name, var);
			if (!saved) {
				shell.error = E_NO_MEMORY;
				assignment_error(assignment.name);
				return (free(text), 1);
			}
			saved->next = *saved_list;
			*saved_list = saved;

			int failed = variable_scalar_set(shell.env, assignment.name, assignment.value, assignment.append, VAR_EXPORTED, 0);
			if (failed) assignment_error(assignment.name);
			free(text);
			return (failed);
		}

	#pragma endregion

	#pragma region "Temporary"

		// Delante de un comando externo o de un builtin: cada variable se guarda, se asigna
		// exportada y restore_temporary la deja como estaba. Una que falla se avisa y se sigue,
		// como en bash. Devuelve 1 si alguna ha fallado
		int assign_temporary(const t_word *assigns, t_saved_var **saved_list) {
			int failed = 0;

			for (const t_word *word = assigns; word; word = word->next)
				if (assign_temporary_word(word, saved_list)) failed = 1;
			return (failed);
		}

	#pragma endregion

	#pragma region "Restore"

		// En orden inverso, así con a=1 a=2 la última restauración deja el valor original
		void restore_temporary(t_saved_var **saved_list) {
			for (t_saved_var *saved = *saved_list; saved; saved = saved->next) {
				t_var *var = variable_get(shell.env, saved->name, 0);

				if (!saved->existed) {
					if (var) {
						var->flags &= ~VAR_READONLY;
						variable_unset(shell.env, saved->name, 0);
					}
					continue;
				}

				if (!var) {
					variable_scalar_set(shell.env, saved->name, "", 0, 0, 0);
					var = variable_get(shell.env, saved->name, 0);
					if (!var) continue;
				}
				if (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) continue;

				free(var->data.scalar);
				var->data.scalar = saved->value;
				var->flags = saved->flags;
				saved->value = NULL;
				if (var->data.scalar) specials_set(shell.env, saved->name, var->data.scalar);
			}

			saved_free(*saved_list);
			*saved_list = NULL;
		}

	#pragma endregion

#pragma endregion
