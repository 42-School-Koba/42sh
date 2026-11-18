#pragma region "Includes"

	#include "expansion/pattern.h"
	#include "internal/shell.h"
	#include "executor/function.h"
	#include "utils/utils.h"

	#include <stdint.h>
	#include <stdlib.h>
	#include <string.h>
	#include <wctype.h>

#pragma endregion

// Motor de patrones de bash: *, ?, [...] con rangos, negación y clases, \ para un carácter
// literal y, con extglob, ?(), *(), +(), @() y !(). Lo usan el globbing, case, ${x#p} y
// compañía y HISTIGNORE. Los patrones llegan con barras: lo que iba entre comillas viene
// escapado (field_pattern), así que no hace falta otra representación.
//
// El patrón y la cadena se pasan a caracteres anchos para que ? y [...] cuenten caracteres
// y no bytes. Un byte que no forma un carácter válido se guarda fuera del rango de Unicode y
// solo coincide consigo mismo

#pragma region "Variables"

	#define RAW_BYTE			0x110000		// base de los bytes que no forman un carácter
	// Patrones de extglob anidados como mucho. Comparar uno anidado cuesta el cubo de su
	// profundidad, y bash se cae por falta de pila mucho antes de acabar: uno más hondo no
	// coincide con nada
	#define PATTERN_MAX_NESTING	128

	typedef enum e_result {
		MATCH_NO,
		MATCH_YES,
		MATCH_ABORT					// la cadena se ha acabado: un * anterior no puede arreglarlo
	} t_result;

	// Comparaciones de extglob sin memoria antes de empezar a guardar resultados: las de casi
	// todos los patrones acaban antes y no reservan nada
	#define MEMO_AFTER			256
	// Resultados guardados como mucho en una comparación, en una tabla del doble (24 MB). Con
	// la tabla llena se sigue comparando sin guardar más
	#define MEMO_MAX			(1 << 19)

	// El resultado de un patrón de extglob con lo que le sigue contra un trozo de la cadena. El
	// patrón y la cadena van como posiciones, y type es el del patrón o el * que repite un +()
	typedef struct s_memo_entry {
		uint32_t	alts;
		uint32_t	pend;
		uint32_t	s;
		uint32_t	send;
		wchar_t		type;
		uint8_t		used;
		uint8_t		result;
	} t_memo_entry;

	// Lo que cambia durante una comparación: si se ha acabado la pila, que la para entera sin
	// buscar más, y los resultados de extglob ya calculados. Sin ellos, +(*|a) contra una
	// cadena que no coincide prueba todas las formas de partirla, 2^n (bash también, y con
	// 24 caracteres tarda más de un minuto)
	typedef struct s_match_state {
		int				stopped;
		size_t			calls;
		t_memo_entry	*memo;
		size_t			memo_size;
		size_t			memo_count;
	} t_match_state;

	// Una comparación en curso: el patrón compilado, el principio de la cadena, para el punto,
	// y su estado
	typedef struct s_matcher {
		const t_pattern	*pattern;
		const wchar_t	*start;
		t_match_state	*state;
	} t_matcher;

#pragma endregion

#pragma region "Wide"

	// El texto en caracteres anchos, terminado en 0, y si se pide, el byte en que empieza cada
	// carácter (con la longitud al final). Devuelve NULL si falla la memoria
	static wchar_t *to_wide(const char *text, size_t len, size_t *wide_len, size_t **offsets) {
		wchar_t		*wide = malloc((len + 1) * sizeof(wchar_t));
		mbstate_t	state = {0};
		size_t		count = 0;

		if (!wide) return (NULL);
		if (offsets) {
			*offsets = malloc((len + 1) * sizeof(size_t));
			if (!*offsets) return (free(wide), NULL);
		}

		for (size_t i = 0; i < len; ) {
			wchar_t	c = 0;
			size_t	size = mbrtowc(&c, text + i, len - i, &state);

			if (size == (size_t)-1 || size == (size_t)-2) {
				memset(&state, 0, sizeof(state));
				c = RAW_BYTE + (unsigned char)text[i];
				size = 1;
			}
			else if (size == 0) size = 1;
			if (offsets) (*offsets)[count] = i;
			wide[count++] = c;
			i += size;
		}
		if (offsets) (*offsets)[count] = len;
		wide[count] = 0;
		*wide_len = count;
		return (wide);
	}

	// Una cadena que se va a comparar muchas veces por trozos, como en ${x//p/r}
	int subject_init(t_subject *subject, const char *string, size_t len) {
		subject->text = to_wide(string, len, &subject->len, &subject->offsets);
		return (subject->text == NULL);
	}

	void subject_free(t_subject *subject) {
		free(subject->text);
		free(subject->offsets);
		subject->text = NULL;
		subject->offsets = NULL;
	}

#pragma endregion

#pragma region "Characters"

	#pragma region "Fold"

		static wchar_t fold(const t_matcher *m, wchar_t c) {
			if (!(m->pattern->flags & PATTERN_CASEFOLD) || c >= RAW_BYTE) return (c);
			return ((wchar_t)towlower((wint_t)c));
		}

		static int char_equal(const t_matcher *m, wchar_t a, wchar_t b) {
			return (a == b || fold(m, a) == fold(m, b));
		}

	#pragma endregion

	#pragma region "Period"

		// Un punto al principio de un nombre solo coincide con un punto escrito en el patrón
		static int leading_period(const t_matcher *m, const wchar_t *s, const wchar_t *send) {
			return ((m->pattern->flags & PATTERN_PERIOD) && s == m->start && s < send && *s == L'.');
		}

	#pragma endregion

	#pragma region "Range"

		// Con globasciiranges, como en bash 5.2 por defecto, los rangos van por el código del
		// carácter. Sin ella, por el orden del locale
		static int collate(wchar_t a, wchar_t b) {
			if (shell.options.globasciiranges || a >= RAW_BYTE || b >= RAW_BYTE) return ((a > b) - (a < b));

			wchar_t left[2] = { a, 0 };
			wchar_t right[2] = { b, 0 };
			return (wcscoll(left, right));
		}

		static int range_has(wchar_t low, wchar_t high, wchar_t c) {
			return (collate(low, c) <= 0 && collate(c, high) <= 0);
		}

		static int in_range(const t_matcher *m, wchar_t low, wchar_t high, wchar_t c) {
			if (range_has(low, high, c)) return (1);
			if (!(m->pattern->flags & PATTERN_CASEFOLD) || c >= RAW_BYTE) return (0);
			return (range_has(low, high, (wchar_t)towlower((wint_t)c)) || range_has(low, high, (wchar_t)towupper((wint_t)c)));
		}

	#pragma endregion

	#pragma region "Class"

		// [:clase:]. word es la de bash: letras, dígitos y _. Una clase desconocida no
		// coincide con nada, como en bash
		static int class_has(const wchar_t *name, size_t len, wchar_t c) {
			char ascii[16];

			if (len >= sizeof(ascii) || c >= RAW_BYTE) return (0);
			for (size_t i = 0; i < len; ++i) {
				if (name[i] <= 0 || name[i] > 127) return (0);
				ascii[i] = (char)name[i];
			}
			ascii[len] = '\0';

			if (!strcmp(ascii, "word")) return (iswalnum((wint_t)c) || c == L'_');
			wctype_t type = wctype(ascii);
			if (!type) return (0);
			return (iswctype((wint_t)c, type) != 0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Bracket"

	#pragma region "Element"

		// [:clase:], [=c=] o [.c.] empezando en p ('['). Devuelve dónde termina (detrás del
		// ']' final) o NULL si no lo es
		static const wchar_t *element_end(const wchar_t *p, const wchar_t *pend) {
			if (p + 1 >= pend || (p[1] != L':' && p[1] != L'=' && p[1] != L'.')) return (NULL);

			wchar_t kind = p[1];
			for (const wchar_t *q = p + 2; q + 1 < pend; ++q)
				if (q[0] == kind && q[1] == L']') return (q + 2);
			return (NULL);
		}

	#pragma endregion

	#pragma region "End"

		// Dónde termina una expresión entre corchetes que empieza en p ('['): detrás de su ']'.
		// NULL si no se cierra y el '[' es un carácter normal
		static const wchar_t *bracket_end(const wchar_t *p, const wchar_t *pend) {
			const wchar_t *q = p + 1;

			if (q < pend && (*q == L'!' || *q == L'^')) q++;
			if (q < pend && *q == L']') q++;
			while (q < pend && *q != L']') {
				const wchar_t *element = NULL;
				if (*q == L'[') element = element_end(q, pend);
				if (element)							q = element;
				else if (*q == L'\\' && q + 1 < pend)	q += 2;
				else									q++;
			}
			if (q >= pend) return (NULL);
			return (q + 1);
		}

	#pragma endregion

	#pragma region "Single"

		// Un carácter de la expresión: escapado, [.c.] o normal. Avanza *q
		static wchar_t bracket_char(const wchar_t **q, const wchar_t *end) {
			const wchar_t *p = *q;

			if (*p == L'[' && p + 1 < end && p[1] == L'.') {
				const wchar_t *element = element_end(p, end);
				if (element && element - p == 5) {
					*q = element;
					return (p[2]);
				}
			}
			if (*p == L'\\' && p + 1 < end) {
				*q = p + 2;
				return (p[1]);
			}
			*q = p + 1;
			return (*p);
		}

	#pragma endregion

	#pragma region "Match"

		// c está en la expresión [...] que va de p ('[') a end (detrás de ']')
		static int bracket_has(const t_matcher *m, const wchar_t *p, const wchar_t *end, wchar_t c) {
			const wchar_t	*q = p + 1;
			const wchar_t	*close = end - 1;
			int				negate = 0;
			int				matched = 0;

			if (*q == L'!' || *q == L'^') {
				negate = 1;
				q++;
			}

			// Un ] al principio es un carácter: bracket_end ya lo ha saltado al buscar el final
			while (q < close) {
				const wchar_t *element = NULL;
				if (*q == L'[' && q + 1 < close && (q[1] == L':' || q[1] == L'=')) element = element_end(q, end);
				if (element) {
					if (q[1] == L':')	matched |= class_has(q + 2, element - q - 4, c);
					else if (element - q == 5) matched |= char_equal(m, q[2], c);
					q = element;
					continue;
				}

				wchar_t low = bracket_char(&q, close);
				if (q + 1 < close && *q == L'-') {
					q++;
					wchar_t high = bracket_char(&q, close);
					matched |= in_range(m, low, high, c);
					continue;
				}
				matched |= char_equal(m, low, c);
			}

			return (matched != negate);
		}

	#pragma endregion

#pragma endregion

#pragma region "Extglob"

	#pragma region "Close"

		// El ')' que cierra el patrón de extglob cuyo contenido empieza en p, o NULL
		static const wchar_t *ext_close(const wchar_t *p, const wchar_t *pend) {
			int depth = 0;

			while (p < pend) {
				const wchar_t *bracket = NULL;
				if (*p == L'[') bracket = bracket_end(p, pend);

				if (bracket)							p = bracket;
				else if (*p == L'\\' && p + 1 < pend)	p += 2;
				else if (*p == L'(')					{ depth++; p++; }
				else if (*p == L')' && !depth)			return (p);
				else if (*p == L')')					{ depth--; p++; }
				else									p++;
			}
			return (NULL);
		}

		// En p empieza un patrón de extglob: ?( *( +( @( o !( con su ')'. Devuelve el ')' o NULL
		static const wchar_t *ext_at(const t_matcher *m, const wchar_t *p, const wchar_t *pend) {
			if (!(m->pattern->flags & PATTERN_EXTGLOB) || p + 1 >= pend || p[1] != L'(') return (NULL);
			if (*p != L'?' && *p != L'*' && *p != L'+' && *p != L'@' && *p != L'!') return (NULL);
			return (ext_close(p + 2, pend));
		}

	#pragma endregion

	#pragma region "Alternatives"

		static t_result match_here(const t_matcher *m, const wchar_t *p, const wchar_t *pend, const wchar_t *s, const wchar_t *send);

		// Alguna de las alternativas separadas por | entre start y end coincide con toda la cadena
		static int alternative_matches(const t_matcher *m, const wchar_t *start, const wchar_t *end, const wchar_t *s, const wchar_t *send) {
			const wchar_t	*alt = start;
			const wchar_t	*p = start;
			int				depth = 0;

			if (m->state->stopped) return (0);
			while (1) {
				if (p == end || (*p == L'|' && !depth)) {
					if (match_here(m, alt, p, s, send) == MATCH_YES) return (1);
					if (p == end) return (0);
					alt = ++p;
					continue;
				}

				const wchar_t *bracket = NULL;
				if (*p == L'[') bracket = bracket_end(p, end);

				if (bracket)							p = bracket;
				else if (*p == L'\\' && p + 1 < end)	p += 2;
				else {
					if (*p == L'(') depth++;
					if (*p == L')') depth--;
					p++;
				}
			}
		}

	#pragma endregion

	#pragma region "Length"

		// Los caracteres que ocupa siempre el patrón p..pend, o -1 si no es fijo porque tiene *
		// o patrones de extglob
		static long fixed_length(const t_matcher *m, const wchar_t *p, const wchar_t *pend) {
			long count = 0;

			while (p < pend) {
				if (*p == L'*' || ext_at(m, p, pend)) return (-1);

				const wchar_t *bracket = NULL;
				if (*p == L'[') bracket = bracket_end(p, pend);

				if (bracket)							p = bracket;
				else if (*p == L'\\' && p + 1 < pend)	p += 2;
				else									p++;
				count++;
			}
			return (count);
		}

	#pragma endregion

	#pragma region "Match"

		static t_result ext_match(const t_matcher *m, wchar_t type, const wchar_t *alts, const wchar_t *close, const wchar_t *pend, const wchar_t *s, const wchar_t *send);

		// type( alternativas ) seguido de rest. *() y +() repiten: después de una coincidencia
		// que avanza, lo que queda es otra vez *() seguido de rest
		static t_result ext_try(const t_matcher *m, wchar_t type, const wchar_t *alts, const wchar_t *close, const wchar_t *pend, const wchar_t *s, const wchar_t *send) {
			const wchar_t	*rest = close + 1;
			const wchar_t	*first = s;
			const wchar_t	*last = send;

			// Si lo que sigue ocupa siempre lo mismo, la parte de !(), @() o ?() solo puede
			// acabar en un sitio: ${s//@(a)/b} no prueba todos los cortes de cada trozo
			if (type == L'!' || type == L'@' || type == L'?') {
				long length = fixed_length(m, rest, pend);
				if (length > send - s) return (MATCH_NO);
				if (length >= 0) first = last = send - length;
			}

			if (type == L'!') {
				if (leading_period(m, s, send)) return (MATCH_NO);
				for (const wchar_t *t = first; t <= last && !m->state->stopped; ++t)
					if (!alternative_matches(m, alts, close, s, t) && match_here(m, rest, pend, t, send) == MATCH_YES) return (MATCH_YES);
				return (MATCH_NO);
			}

			// ?() y *() también valen sin nada
			if ((type == L'?' || type == L'*') && match_here(m, rest, pend, s, send) == MATCH_YES) return (MATCH_YES);

			for (const wchar_t *t = first; t <= last && !m->state->stopped; ++t) {
				if (!alternative_matches(m, alts, close, s, t)) continue;

				if (type == L'@' || type == L'?' || t == s) {
					if (match_here(m, rest, pend, t, send) == MATCH_YES) return (MATCH_YES);
					continue;
				}
				if (ext_match(m, L'*', alts, close, pend, t, send) == MATCH_YES) return (MATCH_YES);
			}

			return (MATCH_NO);
		}

	#pragma endregion

	#pragma region "Memo"

		static size_t memo_hash(const t_memo_entry *key) {
			size_t hash = 14695981039346656037ULL;
			const size_t values[] = { key->alts, key->pend, key->s, key->send, (size_t)key->type };

			for (size_t i = 0; i < sizeof(values) / sizeof(*values); ++i) {
				hash ^= values[i];
				hash *= 1099511628211ULL;
				hash ^= hash >> 29;
			}
			return (hash);
		}

		// La casilla de key en la tabla: la suya si ya está o la vacía donde iría
		static t_memo_entry *memo_slot(t_match_state *state, const t_memo_entry *key) {
			size_t mask = state->memo_size - 1;

			for (size_t i = memo_hash(key) & mask; ; i = (i + 1) & mask) {
				t_memo_entry *entry = &state->memo[i];
				if (!entry->used) return (entry);
				if (entry->alts == key->alts && entry->pend == key->pend && entry->s == key->s && entry->send == key->send && entry->type == key->type) return (entry);
			}
		}

		// Dobla la tabla, o la crea, y vuelve a colocar lo guardado
		static void memo_grow(t_match_state *state) {
			t_memo_entry	*old = state->memo;
			size_t			old_size = state->memo_size;

			state->memo_size = old_size ? old_size * 2 : 1024;
			state->memo = calloc(state->memo_size, sizeof(t_memo_entry));
			for (size_t i = 0; i < old_size; ++i)
				if (old[i].used) *memo_slot(state, &old[i]) = old[i];
			free(old);
		}

		static void memo_store(t_match_state *state, const t_memo_entry *key, t_result result) {
			if (state->memo_count >= MEMO_MAX) return;
			if ((state->memo_count + 1) * 2 > state->memo_size) memo_grow(state);

			t_memo_entry *entry = memo_slot(state, key);
			if (entry->used) return;
			*entry = *key;
			entry->used = 1;
			entry->result = result;
			state->memo_count++;
		}

		// ext_try con memoria: el resultado depende solo del patrón y del trozo de la cadena, así
		// que cada uno se calcula una vez. Lo que da una comparación cortada por la pila no se guarda
		static t_result ext_match(const t_matcher *m, wchar_t type, const wchar_t *alts, const wchar_t *close, const wchar_t *pend, const wchar_t *s, const wchar_t *send) {
			t_match_state *state = m->state;

			if (++state->calls <= MEMO_AFTER) return (ext_try(m, type, alts, close, pend, s, send));

			const wchar_t	*text = m->pattern->text;
			// Posiciones de 32 bits: con algo más largo, sin memoria
			if (pend - text > UINT32_MAX || send - m->start > UINT32_MAX) return (ext_try(m, type, alts, close, pend, s, send));
			t_memo_entry	key = { (uint32_t)(alts - text), (uint32_t)(pend - text), (uint32_t)(s - m->start), (uint32_t)(send - m->start), type, 0, MATCH_NO };

			if (state->memo) {
				const t_memo_entry *entry = memo_slot(state, &key);
				if (entry->used) return ((t_result)entry->result);
			}

			t_result result = ext_try(m, type, alts, close, pend, s, send);
			if (!state->stopped) memo_store(state, &key, result);
			return (result);
		}

	#pragma endregion

#pragma endregion

#pragma region "Match"

	#pragma region "Star"

		// * coincide con cualquier cosa, también nada, salvo un punto al principio
		static t_result star_match(const t_matcher *m, const wchar_t *p, const wchar_t *pend, const wchar_t *s, const wchar_t *send) {
			if (leading_period(m, s, send)) return (MATCH_NO);
			while (p < pend && *p == L'*' && !ext_at(m, p, pend)) p++;
			if (p == pend) return (MATCH_YES);
			// Una \ suelta al final detrás de * no coincide con nada en bash
			if (*p == L'\\' && p + 1 == pend) return (MATCH_NO);

			for (const wchar_t *t = s; t <= send && !m->state->stopped; ++t) {
				t_result result = match_here(m, p, pend, t, send);
				if (result == MATCH_YES) return (MATCH_YES);
				// Sin extglob, si el resto se queda sin cadena, más adelante tampoco coincide
				if (result == MATCH_ABORT && !m->pattern->extended) return (MATCH_ABORT);
			}
			if (m->pattern->extended) return (MATCH_NO);
			return (MATCH_ABORT);
		}

	#pragma endregion

	#pragma region "Plain"

		// Un elemento que no es *: ?, [...] o un carácter, contra el carácter de s. Avanza los dos
		// si coincide
		static int match_element(const t_matcher *m, const wchar_t **p, const wchar_t *pend, const wchar_t **s, const wchar_t *send) {
			wchar_t c = **p;

			if (*s == send) return (0);
			if (c == L'?') {
				if (leading_period(m, *s, send)) return (0);
				(*p)++;
				(*s)++;
				return (1);
			}
			if (c == L'[') {
				const wchar_t *end = bracket_end(*p, pend);
				if (end) {
					if (leading_period(m, *s, send) || !bracket_has(m, *p, end, **s)) return (0);
					*p = end;
					(*s)++;
					return (1);
				}
			}

			if (c == L'\\' && *p + 1 < pend) c = *++(*p);
			if (!char_equal(m, c, **s)) return (0);
			(*p)++;
			(*s)++;
			return (1);
		}

		// Un patrón sin extglob, en bucle: cuando algo no coincide, el último * se queda con un
		// carácter más. Cada elemento que no es * coincide con un solo carácter, así que nunca
		// hace falta volver a un * anterior. Sin recursión, *a*a*a... con miles de * no agota
		// la pila (bash se cae)
		static t_result match_plain(const t_matcher *m, const wchar_t *p, const wchar_t *pend, const wchar_t *s, const wchar_t *send) {
			const wchar_t	*star_p = NULL;
			const wchar_t	*star_s = NULL;

			while (1) {
				if (p < pend && *p == L'*') {
					// * no coincide con un punto al principio, ni siquiera vacío
					if (leading_period(m, s, send)) return (MATCH_NO);
					while (p < pend && *p == L'*') p++;
					if (p == pend) return (MATCH_YES);
					// Una \ suelta al final detrás de * no coincide con nada en bash
					if (*p == L'\\' && p + 1 == pend) return (MATCH_NO);
					star_p = p;
					star_s = s;
					continue;
				}

				if (p == pend && s == send) return (MATCH_YES);
				if (p < pend && match_element(m, &p, pend, &s, send)) continue;

				if (!star_p || star_s == send) return (MATCH_NO);
				p = star_p;
				s = ++star_s;
			}
		}

	#pragma endregion

	#pragma region "Here"

		// El patrón p..pend coincide con toda la cadena s..send. Detrás del último patrón de
		// extglob, o en un patrón sin ellos, en bucle. Lo de antes baja por recursión, que se
		// corta si se acaba la pila
		static t_result match_here(const t_matcher *m, const wchar_t *p, const wchar_t *pend, const wchar_t *s, const wchar_t *send) {
			if (p >= m->pattern->text + m->pattern->plain_from) return (match_plain(m, p, pend, s, send));
			if (m->state->stopped) return (MATCH_NO);
			if (executor_stack_exhausted()) {
				m->state->stopped = 1;
				return (MATCH_NO);
			}

			while (p < pend) {
				const wchar_t *close = ext_at(m, p, pend);
				if (close) return (ext_match(m, *p, p + 2, close, pend, s, send));

				wchar_t c = *p;
				if (c == L'*') return (star_match(m, p, pend, s, send));

				if (c == L'?') {
					if (s == send) return (MATCH_ABORT);
					if (leading_period(m, s, send)) return (MATCH_NO);
					p++;
					s++;
					continue;
				}

				if (c == L'[') {
					const wchar_t *end = bracket_end(p, pend);
					if (end) {
						if (s == send) return (MATCH_ABORT);
						if (leading_period(m, s, send) || !bracket_has(m, p, end, *s)) return (MATCH_NO);
						p = end;
						s++;
						continue;
					}
				}

				if (c == L'\\' && p + 1 < pend) c = *++p;
				if (s == send) return (MATCH_ABORT);
				if (!char_equal(m, c, *s)) return (MATCH_NO);
				p++;
				s++;
			}

			if (s == send) return (MATCH_YES);
			return (MATCH_NO);
		}

	#pragma endregion

#pragma endregion

#pragma region "Compile"

	// Algún patrón de extglob: cambia cómo se recorre con *
	static int has_extended(const t_pattern *pattern) {
		if (!(pattern->flags & PATTERN_EXTGLOB)) return (0);

		for (size_t i = 0; i + 1 < pattern->len; ++i) {
			if (pattern->text[i] == L'\\') {
				i++;
				continue;
			}
			if (pattern->text[i + 1] == L'(' && wcschr(L"?*+@!", pattern->text[i])) return (1);
		}
		return (0);
	}

	// Desde dónde no queda ningún patrón de extglob (plain_from) y si se anidan demasiado
	static void scan_extended(t_pattern *pattern) {
		const wchar_t	*text = pattern->text;
		const wchar_t	*end = text + pattern->len;
		const wchar_t	*closes[PATTERN_MAX_NESTING];
		int				depth = 0;
		t_match_state	state = {0};
		t_matcher		matcher = { pattern, text, &state };

		pattern->plain_from = 0;
		if (!pattern->extended) return;

		for (const wchar_t *p = text; p < end; ++p) {
			while (depth && p > closes[depth - 1]) depth--;
			if (*p == L'\\') {
				p++;
				continue;
			}

			const wchar_t *close = ext_at(&matcher, p, end);
			if (!close) continue;
			if (!depth) pattern->plain_from = (size_t)(close + 1 - text);
			if (depth == PATTERN_MAX_NESTING) {
				pattern->too_deep = 1;
				return;
			}
			closes[depth++] = close;
			p++;
		}
	}

	t_pattern *pattern_compile(const char *pattern, int flags) {
		t_pattern *compiled = calloc(1, sizeof(t_pattern));
		if (!compiled) return (NULL);

		compiled->text = to_wide(pattern, strlen(pattern), &compiled->len, NULL);
		if (!compiled->text) return (free(compiled), NULL);
		compiled->flags = flags;
		compiled->extended = has_extended(compiled);
		scan_extended(compiled);
		t_match_state	state = {0};
		t_matcher		matcher = { compiled, NULL, &state };
		compiled->fixed = fixed_length(&matcher, compiled->text, compiled->text + compiled->len);
		return (compiled);
	}

	void pattern_free(t_pattern *pattern) {
		if (!pattern) return;
		free(pattern->text);
		free(pattern);
	}

	// Los caracteres start..end del sujeto coinciden enteros con el patrón
	int pattern_test_range(const t_pattern *pattern, const t_subject *subject, size_t start, size_t end) {
		t_match_state	state = {0};
		t_matcher		matcher = { pattern, subject->text + start, &state };

		if (pattern->too_deep) return (0);
		int matches = (match_here(&matcher, pattern->text, pattern->text + pattern->len, subject->text + start, subject->text + end) == MATCH_YES);
		free(state.memo);
		return (matches);
	}

	// La cadena de len bytes coincide entera con el patrón
	int pattern_test(const t_pattern *pattern, const char *string, size_t len) {
		t_subject subject;

		if (subject_init(&subject, string, len)) return (0);
		int matches = pattern_test_range(pattern, &subject, 0, subject.len);
		subject_free(&subject);
		return (matches);
	}

	int pattern_match(const char *pattern, const char *string, int flags) {
		t_pattern *compiled = pattern_compile(pattern, flags);
		if (!compiled) return (0);

		int matches = pattern_test(compiled, string, strlen(string));
		pattern_free(compiled);
		return (matches);
	}

#pragma endregion

#pragma region "Magic"

	// El patrón tiene algún carácter especial sin escapar: *, ?, un [ que se cierra o, con
	// extglob, un patrón de extglob. Si no, no se busca en el disco, como en bash
	int pattern_has_magic(const char *pattern, int extglob) {
		for (size_t i = 0; pattern[i]; ++i) {
			char c = pattern[i];

			if (c == '\\') {
				if (pattern[i + 1]) i++;
				continue;
			}
			if (c == '*' || c == '?') return (1);
			if (c == '[' && strchr(pattern + i + 1, ']')) return (1);
			if (extglob && pattern[i + 1] == '(' && strchr("+@!", c)) return (1);
		}
		return (0);
	}

	// El patrón sin las barras que escapan: lo que se compara con un nombre literal
	char *pattern_unescape(const char *pattern, size_t len) {
		char	*out = malloc(len + 1);
		size_t	count = 0;

		if (!out) return (NULL);
		for (size_t i = 0; i < len; ++i) {
			if (pattern[i] == '\\' && i + 1 < len) i++;
			out[count++] = pattern[i];
		}
		out[count] = '\0';
		return (out);
	}

#pragma endregion
