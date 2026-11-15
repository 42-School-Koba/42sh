#pragma region "Includes"

	#include "executor/xtrace.h"
	#include "utils/utils.h"
	#include "executor/executor.h"
	#include "executor/function.h"
	#include "expansion/expansion.h"
	#include "internal/shell.h"
	#include "internal/trap.h"

	#include <regex.h>
	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

// [[ expresión ]], como execute_cond_node de bash. Cada operando se expande cuando hace falta,
// así [[ a || $(cmd) ]] no ejecuta cmd. El código es 0 si se cumple, 1 si no y 2 si la regex
// de =~ no es válida

#pragma region "Regex"

	#pragma region "Rematch"

		// BASH_REMATCH: el texto que ha coincidido con la regex entera y con cada subexpresión
		// (vacío si no ha participado). Si no coincide, queda como un array vacío. Como en bash,
		// es siempre la global, que se crea de nuevo aunque fuera de solo lectura
		static void rematch_set(const char *string, const regmatch_t *matches, size_t count) {
			const char	*name = "BASH_REMATCH";
			t_env		*global = variable_global_env(shell.env);
			t_var		*var = variable_get(global, name, 0);

			if (var) var->flags &= ~VAR_READONLY;
			variable_unset(global, name, 0);
			shell.error = 0;
			if (variable_array_set(global, name, 0, "", 0, 0) || variable_array_clear(global, name)) {
				shell.error = 0;
				return;
			}

			for (size_t i = 0; i < count; ++i) {
				char *text = NULL;

				if (matches[i].rm_so >= 0)	text = strndup(string + matches[i].rm_so, (size_t)(matches[i].rm_eo - matches[i].rm_so));
				else						text = strdup("");
				if (text) variable_array_set(global, name, (long)i, text, 0, 0);
				free(text);
			}
			shell.error = 0;
		}

	#pragma endregion

	#pragma region "Nesting"

		// La pila que gasta regcomp de glibc por cada paréntesis anidado, con margen: unos 700
		// bytes medidos
		#define REGEX_STACK_PER_LEVEL	1024

		// Lo más hondo que se anidan los paréntesis de la regex, sin contar los escapados ni los
		// de dentro de una expresión entre corchetes
		static size_t regex_nesting(const char *pattern) {
			size_t depth = 0, deepest = 0;

			for (const char *p = pattern; *p; ++p) {
				if (*p == '\\' && p[1]) {
					p++;
				} else if (*p == '[') {
					const char *q = p + 1;
					if (*q == '^') q++;
					if (*q == ']') q++;
					while (*q && *q != ']') {
						// [:clase:], [.elemento.] y [=equivalencia=] pueden llevar un ]
						if (*q == '[' && (q[1] == ':' || q[1] == '.' || q[1] == '=')) {
							const char	end[3] = { q[1], ']', '\0' };
							const char	*close = strstr(q + 2, end);
							if (close) {
								q = close + 2;
								continue;
							}
						}
						q++;
					}
					if (!*q) break;
					p = q;
				} else if (*p == '(') {
					if (++depth > deepest) deepest = depth;
				} else if (*p == ')' && depth) {
					depth--;
				}
			}
			return (deepest);
		}

	#pragma endregion

	#pragma region "Match"

		// string =~ pattern con una regex extendida, sin distinguir mayúsculas con nocasematch
		static int regex_match(const char *string, const char *pattern) {
			regex_t	regex;
			int		flags = REG_EXTENDED;

			if (shell.options.nocasematch) flags |= REG_ICASE;
			// regcomp baja por recursión en cada paréntesis, y bash se cae sin pila: una regex
			// que no cabe en la que queda es como una que no compila
			if (regex_nesting(pattern) > executor_stack_left() / REGEX_STACK_PER_LEVEL) return (2);
			if (regcomp(&regex, pattern, flags)) return (2);

			size_t		count = regex.re_nsub + 1;
			regmatch_t	*matches = calloc(count, sizeof(regmatch_t));
			if (!matches) {
				regfree(&regex);
				return (2);
			}

			int matched = (regexec(&regex, string, count, matches, 0) == 0);
			if (matched)	rematch_set(string, matches, count);
			else			rematch_set(string, matches, 0);

			free(matches);
			regfree(&regex);
			return (!matched);
		}

	#pragma endregion

#pragma endregion

#pragma region "Operands"

	#pragma region "Unary"

		// -f palabra, o una palabra sola (-n). Devuelve el código, o -1 si la expansión falla
		static int conditional_unary(const t_cond *cond) {
			char *arg = expand_string(cond->left);
			if (!arg) return (-1);

			// set -x: cada primaria con lo expandido, sin comillas, como bash
			if (xtrace_active()) {
				char *text = ft_strjoin_sep("[[ ", (cond->operator) ? cond->operator : "-n", " ", J_FREE_NONE);
				text = ft_strjoin_sep(text, (*arg) ? arg : "''", " ]]", J_FREE_VAL_1);
				t_cleanup cleanup;
				cleanup_push(&cleanup, free, arg);
				xtrace_owned(text);
				cleanup_pop(&cleanup);
			}

			// En [[ -v ]] la clave de un asociativo ya está expandida: no se vuelve a expandir
			int result = 0;
			if (cond->operator && !strcmp(cond->operator, "-v"))	result = !parameter_is_set(arg, 0, 0);
			else													result = !condition_unary(cond->operator, arg);
			free(arg);
			return (result);
		}

	#pragma endregion

	#pragma region "Binary"

		// La derecha de =, == y != es un patrón, y la de =~ una regex. -eq y compañía evalúan
		// expresiones aritméticas, y < y > usan el orden del locale
		static int conditional_binary(const t_cond *cond) {
			const char	*op = cond->operator;
			int			is_regex = !strcmp(op, "=~");
			int			is_pattern = (!strcmp(op, "=") || !strcmp(op, "==") || !strcmp(op, "!="));
			t_cleanup	cleanup;

			char *left = expand_string(cond->left);
			if (!left) return (-1);

			cleanup_push(&cleanup, release_string, &left);
			char *right = NULL;
			if (is_regex)			right = expand_regex(cond->right);
			else if (is_pattern)	right = expand_pattern(cond->right);
			else					right = expand_string(cond->right);
			cleanup_pop(&cleanup);
			if (!right) return (free(left), -1);

			if (xtrace_active()) {
				char *text = ft_strjoin_sep("[[ ", (*left) ? left : "''", " ", J_FREE_NONE);
				text = ft_strjoin_sep(text, op, " ", J_FREE_VAL_1);
				text = ft_strjoin_sep(text, (*right) ? right : "''", " ]]", J_FREE_VAL_1);
				t_cleanup cleanup_left, cleanup_right;
				cleanup_push(&cleanup_left, free, left);
				cleanup_push(&cleanup_right, free, right);
				xtrace_owned(text);
				cleanup_pop(&cleanup_right);
				cleanup_pop(&cleanup_left);
			}

			int result = 0;
			if (is_regex)			result = regex_match(left, right);
			else if (is_pattern)	result = !condition_binary(left, op, right, CONDITION_PATTERN, "[[");
			else					result = !condition_binary(left, op, right, CONDITION_ARITH | CONDITION_LOCALE, "[[");

			free(left);
			free(right);
			return (result);
		}

	#pragma endregion

#pragma endregion

#pragma region "Evaluate"

	// El código de una expresión, o -1 si una expansión ha fallado o se ha parado la orden.
	// a && (b && c) se recorre en un bucle por la derecha, como lo construye el parser
	static int conditional_evaluate(const t_cond *cond) {
		int result = 0;

		while (cond) {
			switch (cond->type) {
				case COND_UNARY:	result = conditional_unary(cond);	break;
				case COND_BINARY:	result = conditional_binary(cond);	break;
				case COND_NOT:
					result = conditional_evaluate(cond->first);
					if (result >= 0) result = (result == 0);
					break;
				case COND_AND:
				case COND_OR:
					result = conditional_evaluate(cond->first);
					if (result < 0 || executor_stopped()) return (-1);
					if ((cond->type == COND_AND) == (result == 0)) {
						cond = cond->second;
						continue;
					}
					break;
			}
			if (executor_stopped()) return (-1);
			return (result);
		}

		return (result);
	}

	// [[ expresión ]]: la trampa DEBUG va antes, como en bash
	void execute_conditional(const t_node *node) {
		shell.lineno = node->line;
		bash_command_set(node_text(node));
		int skip = trap_run_debug();
		if (executor_stopped()) return;
		if (skip) {
			shell.exit_code = 0;
			return;
		}

		int result = conditional_evaluate(node->conditional.expression);
		if (result < 0)	shell.exit_code = expansion_status();
		else			shell.exit_code = result;
	}

#pragma endregion
