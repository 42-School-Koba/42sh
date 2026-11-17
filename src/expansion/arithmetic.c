#pragma region "Includes"

	#include "expansion/expansion.h"
	#include "executor/assign.h"
	#include "executor/function.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <ctype.h>
	#include <limits.h>
	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

// Evaluador aritmético de $(( )), $[ ], (( )), for (( )), let, los índices de los arrays
// indexados y declare -i. Enteros de 64 bits que se desbordan dando la vuelta, con la
// precedencia y los mensajes de bash. Sigue la forma de expr.c de bash: el lector de tokens
// guarda dónde empieza el último (lasttp), que es lo que muestra "error token is", y mira el
// token siguiente a un nombre para saber si es una asignación (x = ...) o un postincremento
// (x++). En vez de saltar con longjmp, un error deja g_arith.failed y cada nivel vuelve sin
// hacer nada más, así cada uno libera lo suyo

#pragma region "Variables"

	#define ARITH_MAX_DEPTH		1024	// niveles de variables que se evalúan dentro de otras, como bash

	// Los operadores de un carácter son el propio carácter, como en bash
	enum e_arith_token {
		TOKEN_NONE = 0,
		TOKEN_EQEQ, TOKEN_NEQ, TOKEN_LEQ, TOKEN_GEQ, TOKEN_STR, TOKEN_NUM, TOKEN_LAND, TOKEN_LOR,
		TOKEN_LSH, TOKEN_RSH, TOKEN_OP_ASSIGN, TOKEN_COND, TOKEN_POWER,
		TOKEN_PREINC, TOKEN_PREDEC, TOKEN_POSTINC, TOKEN_POSTDEC
	};

	// La variable del último nombre leído, con el índice ya evaluado si es un elemento de un
	// array indexado, para asignarle sin evaluar el índice otra vez (a[i++] += 1)
	typedef struct s_lvalue {
		const char	*name;				// texto del token (apunta a tokstr), o NULL
		long		index;				// -1 si no es un elemento de un indexado
	} t_lvalue;

	// Una expresión en curso. Una variable cuyo valor se evalúa tiene la suya
	typedef struct s_arith {
		char		*expression;		// copia que se corta mientras se lee un número
		char		*tp;				// por dónde va la lectura
		char		*lasttp;			// dónde empieza el último token
		int			curtok;
		int			lasttok;
		int			assigntok;			// el operador de un op=
		char		*tokstr;			// el nombre del último TOKEN_STR
		long		tokval;
		int			noeval;				// dentro de la rama que no se evalúa: no se asigna nada
		t_lvalue	lval;
	} t_arith;

	static struct {
		int			depth;
		int			failed;
		const char	*command;			// prefijo de los errores: ((, let o el nombre de ${x:...}
		const char	*context;			// el builtin que está asignando, para declare -i
		int			expand_keys;		// la clave de un asociativo se expande (ver arith_evaluate)
	} g_arith;

#pragma endregion

#pragma region "Helpers"

	#pragma region "Characters"

		static int is_blank(char c) {
			return (c == ' ' || c == '\t' || c == '\n');
		}

		static int is_name_start(char c) {
			return (c == '_' || isalpha((unsigned char)c));
		}

		static int is_name_char(char c) {
			return (c == '_' || isalnum((unsigned char)c));
		}

		static int is_arithop(int c) {
			return (c && strchr("=><+-*/%!()&|^~?:,", c) != NULL);
		}

		static int is_multiop(int c) {
			return (c == TOKEN_EQEQ || c == TOKEN_NEQ || c == TOKEN_LEQ || c == TOKEN_GEQ || c == TOKEN_LAND
				|| c == TOKEN_LOR || c == TOKEN_LSH || c == TOKEN_RSH || c == TOKEN_OP_ASSIGN || c == TOKEN_COND
				|| c == TOKEN_POWER || c == TOKEN_PREINC || c == TOKEN_PREDEC || c == TOKEN_POSTINC || c == TOKEN_POSTDEC);
		}

	#pragma endregion

	#pragma region "Error"

		// "expresión: mensaje (error token is "...")", con la expresión sin los blancos del
		// principio y el texto desde el último token
		static void arith_error(const t_arith *ar, const char *message) {
			if (g_arith.failed) return;
			g_arith.failed = 1;

			const char *expression = "";
			const char *token = "";
			if (ar && ar->expression)	expression = ar->expression;
			if (ar && ar->lasttp)		token = ar->lasttp;
			while (is_blank(*expression)) expression++;

			if (g_arith.command)	error_print("%s: %s: %s (error token is \"%s\")", g_arith.command, expression, message, token);
			else					error_print("%s: %s (error token is \"%s\")", expression, message, token);
		}

	#pragma endregion

	#pragma region "Wrapping"

		// Las operaciones dan la vuelta como en bash, sin el comportamiento indefinido de C
		static long wrap_add(long a, long b)	{ return ((long)((unsigned long)a + (unsigned long)b)); }
		static long wrap_sub(long a, long b)	{ return ((long)((unsigned long)a - (unsigned long)b)); }
		static long wrap_mul(long a, long b)	{ return ((long)((unsigned long)a * (unsigned long)b)); }

		// Un desplazamiento usa los 6 bits bajos, como la instrucción de x86 que hace bash
		static long shift_left(long a, long b)	{ return ((long)((unsigned long)a << (b & 63))); }
		static long shift_right(long a, long b)	{ return (a >> (b & 63)); }

		static long power(long base, long exponent) {
			long result = 1;

			while (exponent) {
				if (exponent & 1) result = wrap_mul(result, base);
				exponent >>= 1;
				base = wrap_mul(base, base);
			}
			return (result);
		}

		// / y %, con LONG_MIN / -1 como bash. El divisor ya no es 0
		static long divide(long a, long b, int modulo) {
			if (modulo && a == LONG_MIN && b == -1)	return (0);
			if (a == LONG_MIN && b == -1)			return (LONG_MIN);
			if (modulo)								return (a % b);
			return (a / b);
		}

	#pragma endregion

#pragma endregion

#pragma region "Shell Variables"

	static long subexpr(t_arith *parent, const char *text);

	#pragma region "Bind"

		// nombre=valor o nombre[índice]=valor con assign_text, que aplica los atributos y avisa
		// de los errores. Como en bash, solo una variable de solo lectura, o un índice que no se
		// puede evaluar, terminan la expresión (sin más mensajes): a[-9]=1 avisa y sigue
		static void bind_text(const char *name, size_t len, const char *subscript, long value) {
			char number[32];

			snprintf(number, sizeof(number), "%ld", value);
			char *text = ft_strndup(name, len);
			if (text && subscript) text = ft_strjoin_sep(text, "[", subscript, J_FREE_VAL_1);
			if (text && subscript) text = ft_strjoin(text, "]", J_FREE_VAL_1);
			if (text) text = ft_strjoin_sep(text, "=", number, J_FREE_VAL_1);
			if (!text) {
				g_arith.failed = 1;
				return;
			}

			int flags = 0;
			if (shell.options.allexport) flags = VAR_EXPORTED;
			shell.error = 0;
			// Con el índice ya separado, el = está justo detrás de su ]: la clave puede llevar otro ]
			long equals = -1;
			if (subscript) equals = (long)(len + strlen(subscript) + 2);
			int failed = assign_text_at(text, equals, NULL, flags, 0, 0);
			if (failed && (shell.error == E_VAR_READONLY || shell.error == E_VAR_ARITHMETIC || shell.error == E_NO_MEMORY || shell.discard || shell.exit)) g_arith.failed = 1;
			free(text);
		}

		// nombre o nombre[índice]. En un asociativo la clave se expande o no según expand_keys
		static void bind_variable(const char *token, long value) {
			if (!token || !*token) return;

			const char *bracket = strchr(token, '[');
			if (bracket) {
				size_t	len = (size_t)(bracket - token);
				char	*name = ft_strndup(token, len);
				t_var	*var = NULL;
				if (name) var = variable_get(shell.env, name, 1);
				shell.error = 0;
				free(name);
				if (var && (var->flags & VAR_ASSOCIATIVE)) {
					char *key = ft_strndup(bracket + 1, strlen(bracket + 1) - 1);
					if (key && g_arith.expand_keys) {
						char *expanded = expand_text(key, strlen(key), SEGMENT_WORD, 0);
						free(key);
						key = expanded;
					}
					if (!key) {
						g_arith.failed = 1;
						return;
					}
					bind_text(token, len, key, value);
					free(key);
					return;
				}
			}
			bind_text(token, strlen(token), NULL, value);
		}

		// Un elemento de un indexado con el índice ya evaluado
		static void bind_element(const char *token, long index, long value) {
			char subscript[32];

			snprintf(subscript, sizeof(subscript), "%ld", index);
			bind_text(token, strcspn(token, "["), subscript, value);
		}

		// Asigna al último nombre leído: a su elemento si ya se evaluó el índice
		static void bind_lvalue(t_arith *ar, const char *token, long value) {
			if (ar->noeval) return;
			if (ar->lval.name && ar->lval.index != -1)	bind_element(ar->lval.name, ar->lval.index, value);
			else										bind_variable(token, value);
		}

	#pragma endregion

	#pragma region "Lookup"

		// El valor de nombre[índice]. En un indexado el índice es aritmético, y uno negativo que
		// no llega a ningún elemento avisa y vale 0, como en bash. Devuelve 1 si el índice da error
		static int element_value(const char *name, const char *subscript, const char **value, long *index, int *exists) {
			t_var	*var = variable_get(shell.env, name, 1);
			int		stack = function_stack_count(name);

			shell.error = 0;
			*exists = (var != NULL || stack >= 0);
			if (var && (var->flags & VAR_ASSOCIATIVE)) {
				char *key = NULL;
				if (g_arith.expand_keys)	key = expand_text(subscript, strlen(subscript), SEGMENT_WORD, 0);
				else						key = ft_strdup(subscript);
				if (!key) return (1);
				*value = variable_assoc_get(shell.env, name, key);
				free(key);
				return (0);
			}

			if (!strcmp(subscript, "@") || !strcmp(subscript, "*")) {
				error_print("%s[%s]: bad array subscript", name, subscript);
				return (0);
			}
			if (arith_subscript(subscript, index)) return (1);
			if (*index < 0) {
				long count = stack;
				if (stack < 0 && var && (var->flags & VAR_ARRAY))	count = index_add(variable_array_max_index(var), 1);
				else if (stack < 0)									count = (var && var->data.scalar);
				*index = index_add(*index, count);
				if (*index < 0) {
					error_print("%s: bad array subscript", name);
					*index = -1;
					return (0);
				}
			}

			if (stack >= 0 && *index <= INT_MAX)		*value = function_stack_get(name, (int)*index);
			else if (stack >= 0)						*value = NULL;
			else if (var && (var->flags & VAR_ARRAY))	*value = variable_array_get(shell.env, name, *index);
			else if (var && *index == 0)				*value = var->data.scalar;
			return (0);
		}

		// El valor de una variable que aparece en la expresión (expr_streval de bash): su texto se
		// evalúa a su vez. Con set -u, una que no existe termina como en ${x}
		static long variable_value(t_arith *ar, const char *token, int subscripted) {
			if (ar->noeval) return (0);

			size_t		len = strcspn(token, "[");
			char		*name = ft_strndup(token, len);
			char		*subscript = NULL;
			const char	*value = NULL;
			long		index = -1;
			int			exists = 0;
			char		*reference_base = NULL, *reference_subscript = NULL;

			if (!name) return (g_arith.failed = 1, 0);
			if (subscripted) {
				subscript = ft_strndup(token + len + 1, strlen(token) - len - 2);
				t_cleanup name_cleanup, subscript_cleanup;
				cleanup_push(&name_cleanup, release_string, &name);
				cleanup_push(&subscript_cleanup, release_string, &subscript);
				int failed = (!subscript || element_value(name, subscript, &value, &index, &exists));
				cleanup_pop(&subscript_cleanup);
				cleanup_pop(&name_cleanup);
				if (failed) {
					free(name);
					free(subscript);
					return (g_arith.failed = 1, 0);
				}
			} else if (variable_reference_element(shell.env, name, &reference_base, &reference_subscript)) {
				// Una referencia a un elemento (declare -n r='a[1]') vale lo que el elemento
				t_cleanup base_cleanup, subscript_cleanup;
				cleanup_push(&base_cleanup, release_string, &reference_base);
				cleanup_push(&subscript_cleanup, release_string, &reference_subscript);
				int failed = element_value(reference_base, reference_subscript, &value, &index, &exists);
				cleanup_pop(&subscript_cleanup);
				cleanup_pop(&base_cleanup);
				free(reference_base);
				free(reference_subscript);
				if (failed) {
					free(name);
					return (g_arith.failed = 1, 0);
				}
			} else {
				t_var *var = variable_get(shell.env, name, 1);
				shell.error = 0;
				exists = (var != NULL);
				if (var && (var->flags & VAR_ARRAY))			value = variable_array_get(shell.env, name, 0);
				else if (var && (var->flags & VAR_ASSOCIATIVE))	value = variable_assoc_get(shell.env, name, "0");
				else if (var)									value = var->data.scalar;
			}

			if (!exists && shell.options.nounset) {
				error_print("%s: unbound variable", name);
				expansion_fatal();
				free(name);
				free(subscript);
				return (g_arith.failed = 1, 0);
			}

			// El valor puede cambiar al evaluarlo (x='x=5'): se evalúa una copia
			char	*copy = NULL;
			long	result = 0;
			if (value && *value) copy = ft_strdup(value);
			free(name);
			free(subscript);
			if (value && *value && !copy) return (g_arith.failed = 1, 0);
			t_cleanup cleanup;
			cleanup_push(&cleanup, release_string, &copy);
			if (copy) result = subexpr(ar, copy);
			cleanup_pop(&cleanup);
			free(copy);

			ar->lval.name = token;
			ar->lval.index = -1;
			if (subscripted) ar->lval.index = index;
			return (result);
		}

	#pragma endregion

#pragma endregion

#pragma region "Tokens"

	static void readtok(t_arith *ar);

	#pragma region "Token String"

		static void tokstr_free(t_arith *ar) {
			if (ar->lval.name && ar->lval.name == ar->tokstr) {
				ar->lval.name = NULL;
				ar->lval.index = -1;
			}
			free(ar->tokstr);
			ar->tokstr = NULL;
		}

	#pragma endregion

	#pragma region "Number"

		// Una constante: decimal, 0 octal, 0x hexadecimal o base#número con bases de 2 a 64
		// (10 a 35 con a-z, 36 a 61 con A-Z, después @ y _). Hasta la base 36 las mayúsculas
		// valen como minúsculas
		static long number_value(t_arith *ar, const char *text) {
			const char		*s = text;
			int				base = 10;
			int				found_base = 0;
			unsigned long	value = 0;

			if (*s == '0') {
				s++;
				if (!*s) return (0);
				if (*s == 'x' || *s == 'X') {
					base = 16;
					s++;
				}
				else base = 8;
				found_base = 1;
			}

			for (char c = *s++; c; c = *s++) {
				if (c == '#') {
					if (found_base)							return (arith_error(ar, "invalid number"), 0);
					if (value < 2 || value > 64)			return (arith_error(ar, "invalid arithmetic base"), 0);
					base = (int)value;
					value = 0;
					found_base = 1;
					if (!isalnum((unsigned char)*s) && *s != '_' && *s != '@') return (arith_error(ar, "invalid integer constant"), 0);
					continue;
				}
				if (!isalnum((unsigned char)c) && c != '_' && c != '@') break;

				int digit = 0;
				if (isdigit((unsigned char)c))		digit = c - '0';
				else if (c >= 'a' && c <= 'z')		digit = c - 'a' + 10;
				else if (c >= 'A' && c <= 'Z' && base <= 36)	digit = c - 'A' + 10;
				else if (c >= 'A' && c <= 'Z')		digit = c - 'A' + 36;
				else if (c == '@')					digit = 62;
				else								digit = 63;
				if (digit >= base) return (arith_error(ar, "value too great for base"), 0);
				value = value * (unsigned long)base + (unsigned long)digit;
			}

			return ((long)value);
		}

		// La constante se corta en la propia expresión mientras se lee, así un error muestra solo
		// hasta ella, como en bash
		static void read_number(t_arith *ar) {
			char *end = ar->tp;

			while (isalnum((unsigned char)*end) || *end == '#' || *end == '@' || *end == '_') end++;
			char saved = *end;
			*end = '\0';
			ar->tokval = number_value(ar, ar->tp);
			*end = saved;

			ar->lasttok = ar->curtok;
			ar->curtok = TOKEN_NUM;
			ar->tp = end;
		}

	#pragma endregion

	#pragma region "Name"

		// El ] que cierra un índice, con corchetes dentro y saltando lo que va entre comillas
		static char *subscript_end(char *open) {
			int depth = 0;

			for (char *p = open; *p; ++p) {
				if (*p == '\\' && p[1])	{
					p++;
					continue;
				}
				if (*p == '\'' || *p == '"') {
					char *close = strchr(p + 1, *p);
					if (!close) return (NULL);
					p = close;
					continue;
				}
				if (*p == '[') depth++;
				if (*p == ']' && --depth == 0) return (p);
			}
			return (NULL);
		}

		// El tipo del token que sigue a un nombre, sin evaluar nada. Si es otro nombre, se sigue
		// mirando, como hacen las lecturas anidadas de bash, para dar los mismos errores
		static int peek_token(t_arith *ar, char *after) {
			t_arith saved = *ar;

			ar->tokstr = NULL;
			ar->lval.name = NULL;
			ar->tp = after;
			ar->noeval = -1;
			ar->curtok = TOKEN_STR;
			readtok(ar);
			int peeked = ar->curtok;
			while (!g_arith.failed && ar->curtok == TOKEN_STR) {
				free(ar->tokstr);
				ar->tokstr = NULL;
				readtok(ar);
			}
			free(ar->tokstr);
			*ar = saved;
			return (peeked);
		}

		// Un nombre de variable, con su [índice]. Su valor se evalúa salvo que vaya a recibir una
		// asignación con =. Al mirar el siguiente (noeval a -1) no se evalúa ni se mira más allá
		static void read_name(t_arith *ar) {
			char	*end = ar->tp;
			int		subscripted = 0;

			while (is_name_char(*end)) end++;
			if (*end == '[') {
				char *close = subscript_end(end);
				if (!close) return (arith_error(ar, "bad array subscript"));
				end = close + 1;
				subscripted = 1;
			}

			tokstr_free(ar);
			ar->tokstr = ft_strndup(ar->tp, end - ar->tp);
			if (!ar->tokstr) return ((void)(g_arith.failed = 1));

			ar->tokval = 0;
			if (ar->noeval >= 0) {
				int peeked = peek_token(ar, end);
				if (g_arith.failed) return;
				if (ar->lasttok == TOKEN_PREINC || ar->lasttok == TOKEN_PREDEC || peeked != '=') ar->tokval = variable_value(ar, ar->tokstr, subscripted);
			}

			ar->lasttok = ar->curtok;
			ar->curtok = TOKEN_STR;
			ar->tp = end;
		}

	#pragma endregion

	#pragma region "Operator"

		// ++ y -- delante de un nombre son preincrementos; si no, son dos signos. Detrás de un
		// nombre son postincrementos
		static int increment_token(t_arith *ar, char c, char **cp) {
			int decrement = (c == '-');

			if (ar->curtok == TOKEN_STR && decrement)	return (TOKEN_POSTDEC);
			if (ar->curtok == TOKEN_STR)				return (TOKEN_POSTINC);
			if (ar->curtok == TOKEN_NUM && (ar->lasttok == TOKEN_PREINC || ar->lasttok == TOKEN_PREDEC)) {
				if (decrement)	arith_error(ar, "--: assignment requires lvalue");
				else			arith_error(ar, "++: assignment requires lvalue");
				return (0);
			}

			char *next = *cp;
			while (is_blank(*next)) next++;
			if (is_name_start(*next) && decrement)	return (TOKEN_PREDEC);
			if (is_name_start(*next))				return (TOKEN_PREINC);
			(*cp)--;
			return (c);
		}

		static void read_operator(t_arith *ar, char c) {
			char	*cp = ar->tp + 1;
			char	c1 = *cp++;
			int		token = c;

			if (c == '=' && c1 == '=')			token = TOKEN_EQEQ;
			else if (c == '!' && c1 == '=')		token = TOKEN_NEQ;
			else if (c == '>' && c1 == '=')		token = TOKEN_GEQ;
			else if (c == '<' && c1 == '=')		token = TOKEN_LEQ;
			else if ((c == '<' || c == '>') && c1 == c) {
				token = TOKEN_RSH;
				if (c == '<') token = TOKEN_LSH;
				if (*cp == '=') {
					ar->assigntok = token;
					token = TOKEN_OP_ASSIGN;
					cp++;
				}
			}
			else if (c == '&' && c1 == '&')		token = TOKEN_LAND;
			else if (c == '|' && c1 == '|')		token = TOKEN_LOR;
			else if (c == '*' && c1 == '*')		token = TOKEN_POWER;
			else if ((c == '-' || c == '+') && c1 == c) {
				token = increment_token(ar, c, &cp);
				if (g_arith.failed) return;
			}
			else if (c1 == '=' && strchr("*/%+-&^|", c)) {
				ar->assigntok = c;
				token = TOKEN_OP_ASSIGN;
			}
			else if (!is_arithop(c)) {
				// curtok aún es el anterior
				if (!ar->curtok || is_arithop(ar->curtok) || is_multiop(ar->curtok))	arith_error(ar, "syntax error: operand expected");
				else																	arith_error(ar, "syntax error: invalid arithmetic operator");
				return;
			}
			else cp--;

			ar->lasttok = ar->curtok;
			ar->curtok = token;
			ar->tp = cp;
		}

	#pragma endregion

	#pragma region "Read"

		// El siguiente token. Al final, curtok queda a 0 y lasttp no cambia
		static void readtok(t_arith *ar) {
			char *cp = ar->tp;

			while (is_blank(*cp)) cp++;
			if (!*cp) {
				ar->lasttok = ar->curtok;
				ar->curtok = TOKEN_NONE;
				ar->tp = cp;
				return;
			}

			ar->lasttp = ar->tp = cp;
			if (is_name_start(*cp))				read_name(ar);
			else if (isdigit((unsigned char)*cp))	read_number(ar);
			else									read_operator(ar, *cp);
		}

	#pragma endregion

#pragma endregion

#pragma region "Parser"

	static long exp_comma(t_arith *ar);
	static long exp_conditional(t_arith *ar);
	static long exp_unary(t_arith *ar);

	#pragma region "Primary"

		// ++x y --x
		static long exp_preincrement(t_arith *ar) {
			int token = ar->curtok;

			ar->lasttok = token;
			readtok(ar);
			if (g_arith.failed) return (0);
			if (ar->curtok != TOKEN_STR) return (arith_error(ar, "identifier expected after pre-increment or pre-decrement"), 0);

			long step = 1;
			if (token == TOKEN_PREDEC) step = -1;
			long value = wrap_add(ar->tokval, step);
			if (!ar->noeval && ar->lval.name && ar->lval.index != -1)	bind_element(ar->lval.name, ar->lval.index, value);
			else if (!ar->noeval && ar->tokstr)							bind_variable(ar->tokstr, value);
			if (g_arith.failed) return (0);

			ar->curtok = TOKEN_NUM;		// --x=7 es un error
			readtok(ar);
			return (value);
		}

		// Un número o un nombre. Detrás de un nombre se mira si viene x++ o x--
		static long exp_operand(t_arith *ar) {
			long value = ar->tokval;

			if (ar->curtok == TOKEN_STR) {
				t_arith saved = *ar;

				ar->tokstr = NULL;
				ar->noeval = 1;
				readtok(ar);
				int next = ar->curtok;
				if (next == TOKEN_STR || g_arith.failed) free(ar->tokstr);
				if (g_arith.failed) {
					*ar = saved;
					return (0);
				}

				if (next == TOKEN_POSTINC || next == TOKEN_POSTDEC) {
					ar->tokstr = saved.tokstr;
					ar->noeval = saved.noeval;
					ar->lval = saved.lval;
					ar->lasttok = TOKEN_STR;

					long step = 1;
					if (next == TOKEN_POSTDEC) step = -1;
					bind_lvalue(ar, ar->tokstr, wrap_add(value, step));
					if (g_arith.failed) return (0);
					ar->curtok = TOKEN_NUM;		// x++=7 es un error
				}
				else *ar = saved;
			}

			readtok(ar);
			return (value);
		}

		// ++x, --x, un operando o una expresión entre paréntesis
		static long exp_primary(t_arith *ar) {
			if (ar->curtok == TOKEN_PREINC || ar->curtok == TOKEN_PREDEC) return (exp_preincrement(ar));
			if (ar->curtok == TOKEN_NUM || ar->curtok == TOKEN_STR) return (exp_operand(ar));
			if (ar->curtok != '(') return (arith_error(ar, "syntax error: operand expected"), 0);

			if (executor_stack_exhausted()) return (arith_error(ar, "expression recursion level exceeded"), 0);
			readtok(ar);
			if (g_arith.failed) return (0);
			long value = exp_comma(ar);
			if (g_arith.failed) return (0);
			if (ar->curtok != ')') return (arith_error(ar, "missing `)'"), 0);
			readtok(ar);
			return (value);
		}

	#pragma endregion

	#pragma region "Unary"

		// ! ~ - +, que se aplican a lo que sigue
		static long exp_unary(t_arith *ar) {
			int token = ar->curtok;

			if (token != '!' && token != '~' && token != '-' && token != '+') return (exp_primary(ar));
			if (executor_stack_exhausted()) return (arith_error(ar, "expression recursion level exceeded"), 0);

			readtok(ar);
			if (g_arith.failed) return (0);
			long value = exp_unary(ar);
			if (g_arith.failed) return (0);
			ar->lasttok = TOKEN_NUM;

			if (token == '!') return (!value);
			if (token == '~') return (~value);
			if (token == '-') return (wrap_sub(0, value));
			return (value);
		}

	#pragma endregion

	#pragma region "Power"

		// ** asocia por la derecha. Un exponente negativo es un error
		static long exp_power(t_arith *ar) {
			long value = exp_unary(ar);

			while (!g_arith.failed && ar->curtok == TOKEN_POWER) {
				if (executor_stack_exhausted()) return (arith_error(ar, "expression recursion level exceeded"), 0);
				readtok(ar);
				if (g_arith.failed) return (0);
				long exponent = exp_power(ar);
				if (g_arith.failed) return (0);
				ar->lasttok = TOKEN_NUM;
				if (exponent == 0) return (1);
				if (exponent < 0) return (arith_error(ar, "exponent less than 0"), 0);
				value = power(value, exponent);
			}
			return (value);
		}

	#pragma endregion

	#pragma region "Binary"

		// Precedencia de los operadores binarios que asocian por la izquierda, de menos a más. 0
		// si el token no es uno de ellos
		static int binary_precedence(int token) {
			switch (token) {
				case TOKEN_LOR:									return (1);
				case TOKEN_LAND:								return (2);
				case '|':										return (3);
				case '^':										return (4);
				case '&':										return (5);
				case TOKEN_EQEQ: case TOKEN_NEQ:				return (6);
				case TOKEN_LEQ: case TOKEN_GEQ: case '<': case '>':	return (7);
				case TOKEN_LSH: case TOKEN_RSH:					return (8);
				case '+': case '-':								return (9);
				case '*': case '/': case '%':					return (10);
				default:										return (0);
			}
		}

		// La división por 0 señala lo que hay detrás del operador, y en la rama que no se evalúa
		// no es un error
		static long binary_apply(t_arith *ar, int op, long left, long right, char *after) {
			if ((op == '/' || op == '%') && right == 0) {
				if (!ar->noeval) {
					while (is_blank(*after)) after++;
					ar->lasttp = after;
					return (arith_error(ar, "division by 0"), 0);
				}
				right = 1;
			}

			switch (op) {
				case TOKEN_LOR:		return (left || right);
				case TOKEN_LAND:	return (left && right);
				case '|':			return (left | right);
				case '^':			return (left ^ right);
				case '&':			return (left & right);
				case TOKEN_EQEQ:	return (left == right);
				case TOKEN_NEQ:		return (left != right);
				case TOKEN_LEQ:		return (left <= right);
				case TOKEN_GEQ:		return (left >= right);
				case '<':			return (left < right);
				case '>':			return (left > right);
				case TOKEN_LSH:		return (shift_left(left, right));
				case TOKEN_RSH:		return (shift_right(left, right));
				case '+':			return (wrap_add(left, right));
				case '-':			return (wrap_sub(left, right));
				case '*':			return (wrap_mul(left, right));
				default:			return (divide(left, right, op == '%'));
			}
		}

		// De || a * / %, por precedencias: cada operador lee su lado derecho con los de más
		// precedencia que él. Es lo mismo que una función por nivel, como expr.c de bash, pero
		// un paréntesis no pasa por los diez niveles y caben muchos más anidados. El lado de &&
		// y || que no hace falta se lee sin evaluar
		static long exp_binary(t_arith *ar, int minimum) {
			long value = exp_power(ar);

			while (!g_arith.failed) {
				int op = ar->curtok;
				int precedence = binary_precedence(op);
				if (!precedence || precedence < minimum) break;

				char	*after = ar->tp;
				int		skip = 0;
				if (op == TOKEN_LAND)	skip = (value == 0);
				if (op == TOKEN_LOR)	skip = (value != 0);

				if (skip) ar->noeval++;
				readtok(ar);
				long right = 0;
				if (!g_arith.failed) right = exp_binary(ar, precedence + 1);
				if (skip) ar->noeval--;
				if (g_arith.failed) return (0);

				value = binary_apply(ar, op, value, right, after);
				if (g_arith.failed) return (0);
				ar->lasttok = TOKEN_NUM;
				if (op == TOKEN_LAND || op == TOKEN_LOR) ar->lasttok = op;
			}
			return (value);
		}

	#pragma endregion

	#pragma region "Conditional"

		// c ? a : b. Entre ? y : cabe una lista con comas
		static long exp_conditional(t_arith *ar) {
			long condition = exp_binary(ar, 1);

			if (g_arith.failed || ar->curtok != '?') return (condition);
			if (executor_stack_exhausted()) return (arith_error(ar, "expression recursion level exceeded"), 0);

			// Como en bash, la rama que no toca se lee sin evaluar desde su primer token
			if (!condition) ar->noeval++;
			readtok(ar);
			long first = 0;
			if (!g_arith.failed && (!ar->curtok || ar->curtok == ':')) arith_error(ar, "expression expected");
			if (!g_arith.failed) first = exp_comma(ar);
			if (!condition) ar->noeval--;
			if (g_arith.failed) return (0);
			if (ar->curtok != ':') return (arith_error(ar, "`:' expected for conditional expression"), 0);

			if (condition) ar->noeval++;
			readtok(ar);
			long second = 0;
			if (!g_arith.failed && !ar->curtok) arith_error(ar, "expression expected");
			if (!g_arith.failed) second = exp_conditional(ar);
			if (condition) ar->noeval--;
			if (g_arith.failed) return (0);

			ar->lasttok = TOKEN_COND;
			if (condition) return (first);
			return (second);
		}

	#pragma endregion

	#pragma region "Assignment"

		static long assign_operation(t_arith *ar, int op, long left, long right) {
			if ((op == '/' || op == '%') && right == 0) {
				if (!ar->noeval) return (arith_error(ar, "division by 0"), 0);
				right = 1;
			}

			switch (op) {
				case '*':			return (wrap_mul(left, right));
				case '/':			return (divide(left, right, 0));
				case '%':			return (divide(left, right, 1));
				case '+':			return (wrap_add(left, right));
				case '-':			return (wrap_sub(left, right));
				case TOKEN_LSH:		return (shift_left(left, right));
				case TOKEN_RSH:		return (shift_right(left, right));
				case '&':			return (left & right);
				case '|':			return (left | right);
				case '^':			return (left ^ right);
				default:			return (arith_error(ar, "bug: bad expassign token"), 0);
			}
		}

		// x = y y x op= y, que asocian por la derecha. Lo de la izquierda tiene que ser un nombre
		static long exp_assignment(t_arith *ar) {
			long value = exp_conditional(ar);

			if (g_arith.failed || (ar->curtok != '=' && ar->curtok != TOKEN_OP_ASSIGN)) return (value);
			if (executor_stack_exhausted()) return (arith_error(ar, "expression recursion level exceeded"), 0);

			int		special = (ar->curtok == TOKEN_OP_ASSIGN);
			int		op = ar->assigntok;
			long	left = value;

			if (ar->lasttok != TOKEN_STR)	return (arith_error(ar, "attempted assignment to non-variable"), 0);
			if (!ar->tokstr)				return (arith_error(ar, "syntax error in variable assignment"), 0);

			char		*lhs = ft_strdup(ar->tokstr);
			long		index = -1;
			t_cleanup	cleanup;
			if (ar->lval.name) index = ar->lval.index;
			if (!lhs) return (g_arith.failed = 1, 0);

			cleanup_push(&cleanup, release_string, &lhs);
			readtok(ar);
			if (!g_arith.failed) value = exp_assignment(ar);
			cleanup_pop(&cleanup);
			if (!g_arith.failed && special) value = assign_operation(ar, op, left, value);
			if (g_arith.failed) return (free(lhs), 0);

			if (!ar->noeval && index != -1)	bind_element(lhs, index, value);
			else if (!ar->noeval)			bind_variable(lhs, value);
			free(lhs);
			if (g_arith.failed) return (0);

			tokstr_free(ar);
			return (value);
		}

	#pragma endregion

	#pragma region "Comma"

		static long exp_comma(t_arith *ar) {
			long value = exp_assignment(ar);

			while (!g_arith.failed && ar->curtok == ',') {
				readtok(ar);
				if (g_arith.failed) return (0);
				value = exp_assignment(ar);
			}
			return (value);
		}

	#pragma endregion

#pragma endregion

#pragma region "Evaluate"

	#pragma region "Subexpression"

		static void release_arith(void *data) {
			t_arith *ar = data;

			free(ar->tokstr);
			free(ar->expression);
			ar->tokstr = NULL;
			ar->expression = NULL;
		}

		// Una expresión completa, con su propio estado. parent es la que contiene la variable cuyo
		// valor se evalúa, para el error de recursión, o NULL
		static long subexpr(t_arith *parent, const char *text) {
			const char *start = text;
			while (is_blank(*start)) start++;
			if (!*start) return (0);

			if (g_arith.depth >= ARITH_MAX_DEPTH || executor_stack_exhausted()) {
				t_arith top = {0};
				top.expression = (char *)text;
				if (!parent) parent = &top;
				arith_error(parent, "expression recursion level exceeded");
				return (0);
			}

			t_arith ar;
			memset(&ar, 0, sizeof(t_arith));
			ar.expression = ft_strdup(text);
			if (!ar.expression) return (g_arith.failed = 1, 0);
			ar.tp = ar.expression;
			ar.lval.index = -1;

			// Un índice puede tener una sustitución de comandos, cuyo hijo sale desde aquí dentro
			t_cleanup cleanup;
			cleanup_push(&cleanup, release_arith, &ar);
			g_arith.depth++;
			long value = 0;
			readtok(&ar);
			if (!g_arith.failed) value = exp_comma(&ar);
			if (!g_arith.failed && ar.curtok) arith_error(&ar, "syntax error in expression");
			g_arith.depth--;
			cleanup_pop(&cleanup);

			free(ar.tokstr);
			free(ar.expression);
			if (g_arith.failed) return (0);
			return (value);
		}

	#pragma endregion

	#pragma region "Evaluate"

		// Una expresión ya expandida. command va delante de los errores: ((, let... o NULL.
		// Devuelve 1 si falla, con el error avisado. Un índice que falla, o set -u, además
		// descartan la orden o terminan el shell, como en bash
		static int evaluate(const char *expression, const char *command, long *value, int expand_keys) {
			int			failed = g_arith.failed;
			const char	*saved_command = g_arith.command;
			int			saved_keys = g_arith.expand_keys;

			g_arith.failed = 0;
			g_arith.command = command;
			g_arith.expand_keys = expand_keys;
			*value = subexpr(NULL, expression);
			int result = g_arith.failed;
			g_arith.failed = failed;
			g_arith.command = saved_command;
			g_arith.expand_keys = saved_keys;
			return (result);
		}

		// Una expresión ya expandida, como la de let, la de declare -i o un operando de test: la
		// clave de un asociativo se vuelve a expandir, salvo con assoc_expand_once, como en bash
		int arith_evaluate(const char *expression, const char *command, long *value) {
			return (evaluate(expression, command, value, !shell.options.assoc_expand_once));
		}

		// La de (( )), $(( )) o for (( )), expandida con SEGMENT_ARITH, que deja los índices tal
		// cual: el evaluador los expande una vez
		int arith_evaluate_raw(const char *expression, const char *command, long *value) {
			return (evaluate(expression, command, value, 1));
		}

	#pragma endregion

	#pragma region "Expand"

		// Un texto sin expandir, como el de $(( )) o (( )): se expande como entre comillas
		// dobles, que además se quitan, y se evalúa. Devuelve -1 si falla la expansión
		int arith_expand(const char *text, size_t len, const char *command, long *value) {
			*value = 0;
			char *expanded = expand_text(text, len, SEGMENT_ARITH, 0);
			if (!expanded) return (-1);

			int failed = arith_evaluate_raw(expanded, command, value);
			free(expanded);
			return (failed);
		}

	#pragma endregion

	#pragma region "Status"

		// Tras un error en $(( )) o en ${x:desde}: descarta la orden en su nivel, como cualquier
		// error de expansión, si nada la ha parado ya (set -u termina el shell)
		void arith_discard(void) {
			if (!shell.exit && !shell.discard) expansion_discard();
		}

		// Tras un error en un índice o en una asignación con declare -i, bash vuelve a la entrada
		// principal (top_level_cleanup): termina -c y deja a medias eval y ., y en un script o en
		// modo interactivo sigue con la orden siguiente
		void arith_abandon(void) {
			if (shell.exit || shell.discard == DISCARD_TOP) return;
			expansion_discard();
			shell.discard = DISCARD_TOP;
		}

		// El código de una expresión que ha fallado: 1, o el de la expansión si el error ha
		// parado la orden o el shell (set -u con -c sale con 127, como bash)
		int arith_status(void) {
			if (shell.exit || shell.discard) return (expansion_status());
			return (1);
		}

	#pragma endregion

	#pragma region "Subscript"

		// El índice de un array indexado: se expande y se evalúa. Si falla, se vuelve a la entrada
		// principal, como en bash. Devuelve 1 si falla
		int arith_subscript(const char *subscript, long *value) {
			int failed = arith_expand(subscript, strlen(subscript), NULL, value);

			if (failed > 0) arith_abandon();
			return (failed != 0);
		}

	#pragma endregion

	#pragma region "Integer"

		// La orden de la expresión que se evalúa ahora ((( , let...), o NULL
		const char *arith_running(void) {
			return (g_arith.command);
		}

		// El builtin que asigna (declare, local...), que va delante de los errores de declare -i
		const char *arith_context(const char *builtin) {
			const char *previous = g_arith.context;

			g_arith.context = builtin;
			return (previous);
		}

		// El valor de una asignación a una variable con declare -i. Si falla, se vuelve a la
		// entrada principal, como en bash
		int arith_integer(const char *text, long *value) {
			int failed = arith_evaluate(text, g_arith.context, value);

			if (failed) arith_abandon();
			return (failed);
		}

		// Lo mismo sin volver a la entrada: el error se avisa y la orden sigue, como en las
		// funciones de asignación de RANDOM y SECONDS en bash
		int arith_integer_soft(const char *text, long *value) {
			return (arith_evaluate(text, g_arith.context, value));
		}

	#pragma endregion

#pragma endregion
