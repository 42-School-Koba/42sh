#pragma region "Includes"

	#include "parser/lexer.h"

	#include "internal/shell.h"
	#include "utils/utils.h"

#pragma endregion

#pragma region "Index"

	static unsigned int hash_index(const char *key) {
		unsigned int hash = 0;

		while (*key) hash = (hash * 31) + *key++;
		return (hash % HASH_SIZE);
	}

#pragma endregion

#pragma region "Validate"

	// Como legal_alias_name de bash: cualquier carácter salvo los que separan palabras, las
	// comillas, la barra invertida, $ y /. Devuelve 1 si no vale
	int alias_validate(const char *key) {
		if (!key || !*key) return (1);

		for (const char *c = key; *c; ++c) {
			if (strchr(" \t\n()<>;&|\"'\\`$/", *c)) return (1);
		}
		return (0);
	}

#pragma endregion

#pragma region "Get"

	t_alias *alias_get(const char *key) {
		shell.error = 0;
		if (!key) return (NULL);

		if (alias_validate(key)) return (shell.error = E_ALIAS_INVALID, NULL);

		unsigned int index = hash_index(key);
		t_alias *alias = shell.alias[index];

		while (alias) {
			if (!strcmp(alias->name, key)) return (alias);
			alias = alias->next;
		}

		return (NULL);
	}

	char *alias_get_value(const char *key) {
		if (!key) return (NULL);

		unsigned int index = hash_index(key);
		t_alias *alias = shell.alias[index];

		while (alias) {
			if (!strcmp(alias->name, key)) return (alias->value);
			alias = alias->next;
		}

		return (NULL);
	}

#pragma endregion

#pragma region "Add"

	int alias_add(const char *key, const char *value) {
		if (!key) return (1);

		if (alias_validate(key)) return (shell.error = E_ALIAS_INVALID, 1);

		t_alias *new_alias = alias_get(key);
		if (new_alias) {
			free(new_alias->value);
			if (value)	new_alias->value = ft_strdup(value);
			else		new_alias->value = ft_strdup("");
			if (!new_alias->value) return (shell.error = E_NO_MEMORY, 1);

			return (0);
		}

		unsigned int index = hash_index(key);
		new_alias = calloc(1, sizeof(t_alias));
		if (!new_alias) return (shell.error = E_NO_MEMORY, 1);

		new_alias->name = ft_strdup(key);
		new_alias->value = NULL;
		if (value)	new_alias->value = ft_strdup(value);
		else		new_alias->value = ft_strdup("");
		if (!new_alias->name || !new_alias->value) {
			free(new_alias->name);
			free(new_alias->value);
			free(new_alias);
			return (shell.error = E_NO_MEMORY, 1);
		}

		static long created;
		new_alias->order = ++created;
		new_alias->next = shell.alias[index];
		shell.alias[index] = new_alias;

		return (0);
	}

#pragma endregion

#pragma region "Delete"

	#pragma region "Delete"

		int alias_delete(const char *key) {
			if (!key) return (1);

			unsigned int index = hash_index(key);
			t_alias *alias = shell.alias[index];
			t_alias *prev = NULL;

			while (alias) {
				if (!strcmp(alias->name, key)) {
					if (prev)	prev->next = alias->next;
					else		shell.alias[index] = alias->next;
					free(alias->name);
					free(alias->value);
					free(alias);
					return (0);
				}
				prev = alias;
				alias = alias->next;
			}
			
			return (1);
		}

	#pragma endregion

	#pragma region "Clear"

		void alias_clear() {
			for (int i = 0; i < HASH_SIZE; ++i) {
				if (shell.alias[i]) {
					t_alias *alias = shell.alias[i];
					while (alias) {
						t_alias *next = alias->next;
						free(alias->name);
						free(alias->value);
						free(alias);
						alias = next;
					}
					shell.alias[i] = NULL;
				}
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "Print"

	// Como alias_compare de bash: el primer byte con signo y después strcmp, así que los
	// nombres que empiezan por un carácter no ASCII van delante
	static int alias_compare(const void *first, const void *second) {
		const t_alias	*a = *(t_alias * const *)first;
		const t_alias	*b = *(t_alias * const *)second;
		int				result = (signed char)a->name[0] - (signed char)b->name[0];

		if (!result) result = strcmp(a->name, b->name);
		return (result);
	}

	// Una definición que se relee: alias nombre='valor', con '\'' para las comillas y con --
	// si el nombre empieza por un guion
	static void alias_append(t_text *out, const t_alias *alias) {
		text_append(out, "alias ", 6);
		if (alias->name[0] == '-') text_append(out, "-- ", 3);
		text_append(out, alias->name, strlen(alias->name));
		text_append(out, "='", 2);
		for (const char *c = alias->value; *c; ++c) {
			if (*c == '\'')	text_append(out, "'\\''", 4);
			else			text_append(out, c, 1);
		}
		text_append(out, "'\n", 2);
	}

	// Una sola definición. Devuelve 1 si falla al escribir, con errno
	int alias_print_one(const t_alias *alias) {
		t_text	out = {0};

		alias_append(&out, alias);
		int failed = (write_all(STDOUT_FILENO, out.value, out.len) != 0);
		text_free(&out);
		return (failed);
	}

	// Todas, en el orden de bash. Devuelve 1 si falla al escribir, con errno, o sin memoria,
	// con shell.error
	int alias_print(void) {
		size_t count = 0;

		shell.error = 0;
		for (unsigned int index = 0; index < HASH_SIZE; index++) {
			for (t_alias *alias = shell.alias[index]; alias; alias = alias->next) count++;
		}
		if (!count) return (0);

		t_alias **sorted = malloc(count * sizeof(t_alias *));
		if (!sorted) return (shell.error = E_NO_MEMORY, 1);

		size_t i = 0;
		for (unsigned int index = 0; index < HASH_SIZE; ++index) {
			for (t_alias *alias = shell.alias[index]; alias; alias = alias->next) sorted[i++] = alias;
		}
		qsort(sorted, count, sizeof(t_alias *), alias_compare);

		t_text out = {0};
		for (i = 0; i < count; ++i) alias_append(&out, sorted[i]);
		free(sorted);

		int failed = (write_all(STDOUT_FILENO, out.value, out.len) != 0);
		text_free(&out);
		return (failed);
	}

#pragma endregion
