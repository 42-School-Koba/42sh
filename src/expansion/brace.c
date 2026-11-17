#pragma region "Includes"

	#include "expansion/expansion.h"
	#include "executor/function.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <ctype.h>
	#include <errno.h>
	#include <limits.h>
	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

// Expansión de llaves, como braces.c de bash: {a,b}, {1..10..2}, {a..z}, anidadas y en
// cualquier parte de la palabra. Va antes que todas las demás y solo mira los caracteres sin
// comillas escritos en la palabra: cada uno es un elemento, y cada segmento entre comillas o
// expansión ($x, $(...)...) es un elemento opaco, que pasa entero a cada resultado.
//
// Los resultados no se guardan: se generan uno a uno y se entregan a quien expande, así
// {1..1000000} no ocupa la memoria de todos sus textos a la vez. Pasado BRACE_MAX resultados en
// una palabra se da un error en vez de agotar la memoria

#pragma region "Variables"

	// Resultados de una palabra. En el fuzzing (SH42_FUZZ y SH42_SANDBOX), menos: con ASan,
	// llegar a dos millones de palabras largas tarda más que el plazo y cuenta como cuelgue
	#if defined(SH42_FUZZ) || defined(SH42_SANDBOX)
		#define BRACE_MAX	2000
	#else
		#define BRACE_MAX	2000000
	#endif
	#define NUMBER_SIZE		32

	// Un elemento de la palabra: un carácter sin comillas, o un segmento entero (part)
	typedef struct s_item {
		const t_part	*part;
		char			c;
	} t_item;

	// Lo que queda por expandir: trozos de texto, cada uno un texto aparte para bash (la palabra,
	// un elemento de una lista o lo que sigue a un grupo), en orden
	typedef struct s_span {
		const t_item		*items;
		size_t				len;
		const struct s_span	*next;
	} t_span;

	// Lo ya decidido del resultado en curso, del último trozo al primero
	typedef struct s_piece {
		const t_item		*items;
		size_t				len;
		const struct s_piece	*prev;
	} t_piece;

	// Lo que deja la barra de {Z..a}: una palabra vacía, como unas comillas vacías
	static const t_part g_quoted_empty = {PART_LITERAL, QUOTE_SINGLE, "", 0, NULL, 0, NULL};

	typedef struct s_brace {
		t_brace_emit	emit;
		void			*data;
		long			count;
		int				failed;
	} t_brace;

	// Lo que encuentra brace_gobbler
	typedef struct s_group {
		size_t	open;
		size_t	close;
		int		found;
	} t_group;

#pragma endregion

#pragma region "Items"

	static int is_char(const t_item *item, char c) {
		return (!item->part && item->c == c);
	}

	// Un { al principio del texto y seguido del final o de }, o rodeado de blancos, no abre nada
	static int ignored_open(const t_span *span, size_t i) {
		if (i) return (0);
		return (i + 1 >= span->len || is_char(&span->items[i + 1], '}'));
	}

	// Como brace_gobbler de bash: desde from, el carácter wanted a nivel 0. Al buscar } solo vale
	// uno que llega después de una coma o de un .. (no pegado al }) a nivel 0. Devuelve su
	// posición, o span->len si no está
	static size_t gobble(const t_span *span, size_t from, char wanted) {
		int level = 0;
		int commas = (wanted != '}');

		for (size_t i = from; i < span->len; ++i) {
			const t_item *item = &span->items[i];
			if (item->part) continue;

			if (item->c == wanted && !level && commas) {
				if (wanted == '{' && ignored_open(span, i)) continue;
				return (i);
			}
			if (item->c == '{')											level++;
			else if (item->c == '}' && level)							level--;
			else if (wanted == '}' && item->c == ',' && !level)			commas++;
			else if (wanted == '}' && item->c == '.' && !level && i + 1 < span->len && is_char(&span->items[i + 1], '.')
				&& !(i + 2 < span->len && is_char(&span->items[i + 2], '}')))	commas++;
		}
		return (span->len);
	}

	// El primer { que abre un grupo con su } (el bucle de brace_expand de bash)
	static t_group find_group(const t_span *span) {
		t_group group = {0, 0, 0};

		for (size_t i = 0; i < span->len; ++i) {
			i = gobble(span, i, '{');
			if (i >= span->len) break;

			size_t close = gobble(span, i + 1, '}');
			if (close < span->len) {
				group.open = i;
				group.close = close;
				group.found = 1;
				break;
			}
		}
		return (group);
	}

#pragma endregion

#pragma region "Emit"

	// Demasiados resultados: la orden se descarta, como un error de expansión
	static void too_many(t_brace *brace) {
		error_print("brace expansion: too many words (more than %d)", BRACE_MAX);
		expansion_discard();
		brace->failed = 1;
	}

	// Un segmento nuevo al final de la lista, con su propia copia del texto
	static t_part *add_part(t_part ***tail, const t_part *model, const char *value, size_t len) {
		t_part *part = lex_alloc(sizeof(t_part));

		memset(part, 0, sizeof(t_part));
		if (model) *part = *model;
		part->value = lex_alloc(len + 1);
		if (len) memcpy(part->value, value, len);
		part->value[len] = '\0';
		part->len = len;
		part->bodies = NULL;
		part->next = NULL;
		**tail = part;
		*tail = &part->next;
		return (part);
	}

	static int is_name_char(char c) {
		return (c == '_' || isalnum((unsigned char)c));
	}

	// Los elementos de un resultado, ya en orden, como segmentos. Los caracteres seguidos van en
	// un literal y cada opaco es una copia del suyo. Como bash vuelve a leer el texto, un $nombre
	// seguido de letras alarga el nombre: {a,$x}z da az y $xz
	static t_part *items_parts(const t_item *items, size_t count) {
		t_part	*head = NULL;
		t_part	**tail = &head;
		t_text	literal = {0};

		for (size_t i = 0; i <= count; ++i) {
			if (i < count && !items[i].part) {
				text_append_char(&literal, items[i].c);
				continue;
			}
			if (literal.len || literal.value) {
				t_part model = {PART_LITERAL, QUOTE_NONE, NULL, 0, NULL, 0, NULL};
				add_part(&tail, &model, literal.value, literal.len);
				text_free(&literal);
			}
			if (i == count) break;

			const t_part *part = items[i].part;
			t_text value = {0};
			text_append(&value, part->value, part->len);
			if (part->type == PART_PARAMETER && part->len && is_name_char(part->value[0]) && !isdigit((unsigned char)part->value[0])) {
				while (i + 1 < count && !items[i + 1].part && is_name_char(items[i + 1].c)) text_append_char(&value, items[++i].c);
			}
			add_part(&tail, part, value.value, value.len);
			text_free(&value);
		}
		return (head);
	}

	// Un resultado: los trozos decididos, en orden
	static void emit(t_brace *brace, const t_piece *prefix) {
		if (brace->failed) return;
		if (++brace->count > BRACE_MAX) return (too_many(brace));

		size_t count = 0;
		for (const t_piece *piece = prefix; piece; piece = piece->prev) count += piece->len;
		t_item *items = lex_alloc((count + 1) * sizeof(t_item));
		size_t index = count;
		for (const t_piece *piece = prefix; piece; piece = piece->prev) {
			index -= piece->len;
			memcpy(items + index, piece->items, piece->len * sizeof(t_item));
		}

		t_part		*parts = items_parts(items, count);
		t_cleanup	cleanup;
		free(items);
		expansion_hold(&cleanup, release_parts, &parts);
		if (brace->emit(brace->data, parts)) brace->failed = 1;
		cleanup_pop(&cleanup);
		part_free(parts);
	}

#pragma endregion

#pragma region "Sequence"

	typedef enum e_seq_type {
		SEQ_BAD,
		SEQ_INT,
		SEQ_CHAR
	} t_seq_type;

	typedef struct s_seq {
		t_seq_type	type;
		long		start;
		long		end;
		long		incr;
		int			width;				// relleno con ceros, o 0
	} t_seq;

	#pragma region "Parse"

		// legal_number de bash: un entero entero, con signo y blancos alrededor, sin desbordar
		static int legal_number(const char *text, long *value) {
			char *end = NULL;

			errno = 0;
			*value = strtol(text, &end, 10);
			if (errno == ERANGE || end == text) return (0);
			while (*end == ' ' || *end == '\t') end++;
			return (*end == '\0');
		}

		// Ancho con ceros de un término: 05 o -05
		static int zero_width(const char *term, size_t len) {
			if (len > 1 && term[0] == '0') return ((int)len);
			if (len > 2 && term[0] == '-' && term[1] == '0') return ((int)len);
			return (0);
		}

		// expand_seqterm de bash: x..y o x..y..paso, con enteros o con una letra a cada lado
		static t_seq parse_sequence(const char *text) {
			t_seq		seq = {SEQ_BAD, 0, 0, 1, 0};
			const char	*dots = strstr(text, "..");
			if (!dots) return (seq);

			size_t	lhs_len = dots - text;
			char	*lhs = ft_strndup(text, lhs_len);
			const char *rhs = dots + 2;
			if (!lhs || !*lhs || !*rhs) return (free(lhs), seq);

			t_seq_type lhs_type = SEQ_BAD;
			if (legal_number(lhs, &seq.start))									lhs_type = SEQ_INT;
			else if (isalpha((unsigned char)lhs[0]) && !lhs[1])					lhs_type = SEQ_CHAR;

			t_seq_type	rhs_type = SEQ_BAD;
			char		*end = NULL;
			if (isdigit((unsigned char)rhs[0]) || ((rhs[0] == '+' || rhs[0] == '-') && isdigit((unsigned char)rhs[1]))) {
				errno = 0;
				seq.end = strtol(rhs, &end, 10);
				if (errno != ERANGE && (!*end || *end == '.')) rhs_type = SEQ_INT;
			} else if (isalpha((unsigned char)rhs[0]) && (!rhs[1] || rhs[1] == '.')) {
				rhs_type = SEQ_CHAR;
				end = (char *)rhs + 1;
			}

			size_t rhs_len = 0;
			if (rhs_type != SEQ_BAD) {
				rhs_len = end - rhs;
				if (end[0] == '.' && end[1] == '.' && end[2]) {
					errno = 0;
					seq.incr = strtol(end + 2, &end, 10);
					if (errno == ERANGE) rhs_type = SEQ_BAD;
				}
				if (*end) rhs_type = SEQ_BAD;
			}

			if (lhs_type != rhs_type || lhs_type == SEQ_BAD) {
				free(lhs);
				seq.type = SEQ_BAD;
				return (seq);
			}

			seq.type = lhs_type;
			if (seq.type == SEQ_CHAR) {
				seq.start = (unsigned char)lhs[0];
				seq.end = (unsigned char)rhs[0];
			} else {
				int lhs_width = zero_width(lhs, lhs_len);
				int rhs_width = zero_width(rhs, rhs_len);
				if (lhs_width || rhs_width) {
					seq.width = lhs_width;
					if (rhs_width > seq.width)		seq.width = rhs_width;
					if ((int)lhs_len > seq.width)	seq.width = (int)lhs_len;
					if ((int)rhs_len > seq.width)	seq.width = (int)rhs_len;
				}
			}
			free(lhs);
			return (seq);
		}

	#pragma endregion

	#pragma region "Count"

		// Como mkseq de bash: el paso va hacia el final, 0 es 1, y lo que desbordaría no vale.
		// Devuelve cuántos términos tiene, o -1
		static long sequence_count(t_seq *seq) {
			if (!seq->incr) seq->incr = 1;
			if (seq->incr == LONG_MIN) return (-1);
			if (seq->start > seq->end && seq->incr > 0)			seq->incr = -seq->incr;
			else if (seq->start < seq->end && seq->incr < 0)	seq->incr = -seq->incr;

			long distance = 0;
			if (__builtin_sub_overflow(seq->end, seq->start, &distance)) return (-1);
			if (distance == LONG_MIN) return (-1);
			if (distance < 0) distance = -distance;

			// Como bash, una secuencia de más de INT_MAX términos no se expande
			long step = seq->incr;
			if (step < 0) step = -step;
			if (distance / step > INT_MAX - 3) return (-1);
			return (distance / step + 1);
		}

	#pragma endregion

	#pragma region "Term"

		// El texto de un término. Con relleno, como el %0*d de bash sobre un int
		static void sequence_term(const t_seq *seq, long n, char *out) {
			if (seq->type == SEQ_CHAR) {
				out[0] = (char)n;
				out[1] = '\0';
			}
			else if (seq->width)	snprintf(out, NUMBER_SIZE, "%0*d", seq->width, (int)n);
			else					snprintf(out, NUMBER_SIZE, "%ld", n);
		}

	#pragma endregion

#pragma endregion

#pragma region "Walk"

	static void walk(t_brace *brace, const t_piece *prefix, const t_span *rest);

	#pragma region "List"

		// {a,b,c}: cada elemento, separado por las comas a nivel 0, es un texto que se expande a
		// su vez, seguido de lo que hay detrás del grupo
		static void walk_list(t_brace *brace, const t_piece *prefix, const t_span *amble, const t_span *after) {
			size_t start = 0;

			while (!brace->failed) {
				size_t comma = gobble(amble, start, ',');
				t_span element = {amble->items + start, comma - start, after};

				walk(brace, prefix, &element);
				if (comma >= amble->len) break;
				start = comma + 1;
			}
		}

	#pragma endregion

	#pragma region "Sequence"

		// {x..y..paso}: cada término, seguido de lo que hay detrás. Devuelve 0 si el texto no es
		// una secuencia válida
		static int walk_sequence(t_brace *brace, const t_piece *prefix, const t_span *amble, const t_span *after) {
			char text[NUMBER_SIZE * 3 + 8];

			if (amble->len >= sizeof(text)) return (0);
			for (size_t i = 0; i < amble->len; ++i) {
				if (amble->items[i].part) return (0);
				text[i] = amble->items[i].c;
			}
			text[amble->len] = '\0';

			t_seq seq = parse_sequence(text);
			if (seq.type == SEQ_BAD) return (0);
			long count = sequence_count(&seq);
			if (count < 0) return (0);
			if (count > BRACE_MAX - brace->count) return (too_many(brace), 1);

			long n = seq.start;
			for (long i = 0; i < count && !brace->failed; ++i) {
				char	term[NUMBER_SIZE];
				t_item	items[NUMBER_SIZE];
				sequence_term(&seq, n, term);

				size_t len = strlen(term);
				for (size_t j = 0; j < len; ++j) items[j] = (t_item){NULL, term[j]};
				// bash deja la barra y después la quita como un escape: queda una palabra vacía
				if (seq.type == SEQ_CHAR && n == '\\') {
					items[0] = (t_item){&g_quoted_empty, 0};
					len = 1;
				}
				t_piece piece = {items, len, prefix};
				walk(brace, &piece, after);
				if (__builtin_add_overflow(n, seq.incr, &n)) break;
			}
			return (1);
		}

	#pragma endregion

	#pragma region "Walk"

		static int has_comma(const t_span *amble) {
			for (size_t i = 0; i < amble->len; ++i)
				if (is_char(&amble->items[i], ',')) return (1);
			return (0);
		}

		// Expande el primer grupo de lo que queda y sigue con el resto, para cada alternativa.
		// Sin grupos, lo que queda completa un resultado
		static void walk(t_brace *brace, const t_piece *prefix, const t_span *rest) {
			if (brace->failed) return;
			if (!rest) return (emit(brace, prefix));
			if (executor_stack_exhausted()) return (too_many(brace));

			t_group group = find_group(rest);
			if (!group.found) {
				t_piece whole = {rest->items, rest->len, prefix};
				return (walk(brace, &whole, rest->next));
			}

			t_piece	before = {rest->items, group.open, prefix};
			t_span	amble = {rest->items + group.open + 1, group.close - group.open - 1, NULL};
			t_span	after = {rest->items + group.close + 1, rest->len - group.close - 1, rest->next};

			if (has_comma(&amble))							return (walk_list(brace, &before, &amble, &after));
			if (walk_sequence(brace, &before, &amble, &after))	return;

			// Una secuencia que no vale se queda como texto. Si no hay nada detrás en este texto,
			// tampoco se buscan más grupos en él, como en bash
			if (group.close + 1 >= rest->len) {
				t_piece whole = {rest->items, rest->len, prefix};
				return (walk(brace, &whole, rest->next));
			}
			t_piece literal = {rest->items, group.close + 1, prefix};
			walk(brace, &literal, &after);
		}

	#pragma endregion

#pragma endregion

#pragma region "Expand"

	static void release_items(void *data) {
		t_item **items = data;

		free(*items);
		*items = NULL;
	}

	// Hay un { sin comillas en la palabra
	static int has_open(const t_part *parts) {
		for (const t_part *part = parts; part; part = part->next)
			if (part->type == PART_LITERAL && part->quote == QUOTE_NONE && memchr(part->value, '{', part->len)) return (1);
		return (0);
	}

	// Entrega a emit cada palabra que sale de las llaves, como una lista de segmentos que solo
	// vale durante la llamada. Sin llaves que expandir, entrega la palabra tal cual. Devuelve 0,
	// o -1 si emit ha fallado o si hay demasiados resultados (ya avisado)
	int brace_expand(const t_part *parts, t_brace_emit emit_word, void *data) {
		if (!shell.options.braceexpand || !has_open(parts)) return (emit_word(data, parts) ? -1 : 0);

		size_t count = 0;
		for (const t_part *part = parts; part; part = part->next) {
			if (part->type == PART_LITERAL && part->quote == QUOTE_NONE)	count += part->len;
			else															count++;
		}

		t_item *items = lex_alloc((count + 1) * sizeof(t_item));
		size_t i = 0;
		for (const t_part *part = parts; part; part = part->next) {
			if (part->type != PART_LITERAL || part->quote != QUOTE_NONE) {
				items[i++] = (t_item){part, 0};
				continue;
			}
			for (size_t j = 0; j < part->len; ++j) items[i++] = (t_item){NULL, part->value[j]};
		}

		t_brace		brace = {emit_word, data, 0, 0};
		t_span		word = {items, count, NULL};
		t_cleanup	cleanup;
		expansion_hold(&cleanup, release_items, &items);
		walk(&brace, NULL, &word);
		cleanup_pop(&cleanup);
		free(items);
		return ((brace.failed) ? -1 : 0);
	}

#pragma endregion
