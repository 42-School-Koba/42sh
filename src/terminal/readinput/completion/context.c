#pragma region "Includes"

	#include "terminal/readinput/completion.h"
	#include "expansion/pattern.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <ctype.h>
	#include <fcntl.h>
	#include <limits.h>
	#include <stdio.h>
	#include <stdint.h>
	#include <stdlib.h>
	#include <string.h>
	#include <unistd.h>

#pragma endregion

// Decide qué se completa en la palabra del cursor. La palabra puede estar a medias, con una
// comilla o un ${ sin cerrar, así que se busca con un recorrido propio que sigue las comillas,
// \, $(, ${ y las comillas invertidas. Lo que va delante de la palabra sí es texto completo:
// se pasa por el lexer, que sabe si la palabra es el nombre de un comando, el destino de una
// redirección o un argumento, igual que al analizar la orden.

#pragma region "Variables"

	#define MAX_FRAMES	64

	typedef enum e_frame_type {
		FRAME_COMMAND,					// $(, $((, <( o >(
		FRAME_BACKTICK,
		FRAME_PAREN,					// subshell
		FRAME_BRACE						// ${
	} t_frame_type;

	// Una construcción abierta que contiene el cursor
	typedef struct s_frame {
		t_frame_type	type;
		size_t			start;			// primer byte dentro de la construcción
		size_t			word_start;		// principio de la palabra de fuera
		t_quote			quote;			// comilla de fuera
	} t_frame;

	// Lo que se sabe del texto hasta el cursor
	typedef struct s_scan {
		t_frame			frames[MAX_FRAMES];
		int				depth;
		t_quote			quote;
		size_t			word_start;
		size_t			dollar;			// principio del nombre detrás de un $, o SIZE_MAX
	} t_scan;

	// El contexto de la orden que hay delante de la palabra
	typedef struct s_command_context {
		int				command_position;
		int				redirect_target;
		char			*command;
		char			*previous;		// palabra anterior de la orden
	} t_command_context;

#pragma endregion

#pragma region "Scan"

	#pragma region "Frames"

		static void frame_push(t_scan *scan, t_frame_type type, size_t start) {
			if (scan->depth >= MAX_FRAMES) return;

			t_frame *frame = &scan->frames[scan->depth++];
			frame->type = type;
			frame->start = start;
			frame->word_start = scan->word_start;
			frame->quote = scan->quote;
			scan->quote = QUOTE_NONE;
		}

		// Cierra la construcción de arriba y vuelve a la palabra y las comillas de fuera
		static t_frame_type frame_pop(t_scan *scan) {
			t_frame *frame = &scan->frames[--scan->depth];

			scan->quote = frame->quote;
			scan->word_start = frame->word_start;
			return (frame->type);
		}

		static int frame_top(const t_scan *scan, t_frame_type type) {
			return (scan->depth && scan->frames[scan->depth - 1].type == type);
		}

	#pragma endregion

	#pragma region "Name Char"

		static int name_char(int c) {
			return (isalnum(c) || c == '_');
		}

	#pragma endregion

	#pragma region "Openers"

		// $(, $((, <(, >(, ${ y comillas invertidas, que se pueden abrir fuera de comillas o entre
		// comillas dobles. Devuelve los bytes que ocupa el que empieza en i, o 0
		static size_t opener(t_scan *scan, const char *line, size_t i, size_t cursor) {
			char c = line[i];
			char next = '\0';

			if (i + 1 < cursor) next = line[i + 1];
			if (c == '$' && next == '(') {
				frame_push(scan, FRAME_COMMAND, i + 2);
				scan->word_start = i + 2;
				return (2);
			}
			if (c == '$' && next == '{') {
				frame_push(scan, FRAME_BRACE, i + 2);
				return (2);
			}
			if ((c == '<' || c == '>') && next == '(' && scan->quote == QUOTE_NONE) {
				frame_push(scan, FRAME_COMMAND, i + 2);
				scan->word_start = i + 2;
				return (2);
			}
			if (c == '`') {
				if (frame_top(scan, FRAME_BACKTICK)) frame_pop(scan);
				else {
					frame_push(scan, FRAME_BACKTICK, i + 1);
					scan->word_start = i + 1;
				}
				return (1);
			}
			return (0);
		}

	#pragma endregion

	#pragma region "Scan"

		// Recorre la línea hasta el cursor
		static void scan_line(const char *line, size_t cursor, t_scan *scan) {
			memset(scan, 0, sizeof(*scan));
			scan->dollar = SIZE_MAX;

			for (size_t i = 0; i < cursor; ++i) {
				char c = line[i];

				// El nombre detrás de un $ acaba en el primer carácter que no puede formar parte de él
				if (scan->dollar != SIZE_MAX && i >= scan->dollar && !name_char((unsigned char)c)) scan->dollar = SIZE_MAX;

				if (scan->quote == QUOTE_SINGLE) {
					if (c == '\'') scan->quote = QUOTE_NONE;
					continue;
				}
				if (c == '\\') {
					i++;
					continue;
				}

				size_t taken = opener(scan, line, i, cursor);
				if (taken) {
					i += taken - 1;
					continue;
				}
				if (c == '$') {
					scan->dollar = i + 1;
					continue;
				}

				if (scan->quote == QUOTE_DOUBLE) {
					if (c == '"') scan->quote = QUOTE_NONE;
					continue;
				}
				if (frame_top(scan, FRAME_BRACE)) {
					if (c == '}') frame_pop(scan);
					continue;
				}

				if (c == '\'')		scan->quote = QUOTE_SINGLE;
				else if (c == '"')	scan->quote = QUOTE_DOUBLE;
				else if (c == '(') {
					frame_push(scan, FRAME_PAREN, i + 1);
					scan->word_start = i + 1;
				}
				else if (c == ')' && scan->depth && !frame_top(scan, FRAME_BACKTICK)) {
					if (frame_pop(scan) == FRAME_PAREN) scan->word_start = i + 1;
				}
				else if (strchr(" \t\n;&|<>", c)) scan->word_start = i + 1;
			}
		}

	#pragma endregion

	#pragma region "Command Start"

		// Primer byte de la orden en la que está la palabra: detrás del último $( o ` sin cerrar
		static size_t command_start(const t_scan *scan) {
			for (int i = scan->depth - 1; i >= 0; --i)
				if (scan->frames[i].type == FRAME_COMMAND || scan->frames[i].type == FRAME_BACKTICK) return (scan->frames[i].start);
			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Unquote"

	#pragma region "Home"

		// Directorio de ~ o de ~usuario, de /etc/passwd (sin NSS, que deja memoria reservada).
		// Vive hasta la siguiente llamada
		static const char *home_of(const char *user) {
			static char	home_copy[PATH_MAX];
			char		*found = NULL;

			if (!*user) {
				const char *home = variable_scalar_get(shell.env, "HOME");
				if (home) return (home);
				found = get_home_by_id(getuid());
			}
			else found = get_home_by_name(user);
			if (!found) return (NULL);

			snprintf(home_copy, sizeof(home_copy), "%s", found);
			free(found);
			return (home_copy);
		}

	#pragma endregion

	#pragma region "Variable"

		// $nombre o ${nombre} en from. Añade su valor y devuelve los bytes que ocupa, o 0
		static size_t expand_variable(const char *line, size_t from, size_t to, t_text *out) {
			size_t	start = from + 1;
			int		brace = (start < to && line[start] == '{');

			if (brace) start++;
			size_t end = start;
			while (end < to && name_char((unsigned char)line[end])) end++;
			if (end == start || (brace && (end >= to || line[end] != '}'))) return (0);

			char *name = ft_strndup(line + start, end - start);
			const char *value = variable_scalar_get(shell.env, name);
			free(name);
			if (value) text_append(out, value, strlen(value));

			return (end - from + brace);
		}

	#pragma endregion

	#pragma region "Unquote"

		// Quita las comillas y las barras del tramo, empezando con la comilla quote, y deja en
		// quote la que queda abierta al final. Con expand, también sustituye ~ al principio y $nombre
		static char *unquote(const char *line, size_t from, size_t to, t_quote *quote, int expand) {
			t_text	out = {0};
			size_t	i = from;

			if (expand && *quote == QUOTE_NONE && i < to && line[i] == '~') {
				size_t end = i + 1;
				while (end < to && line[end] != '/') end++;

				char		*user = ft_strndup(line + i + 1, end - i - 1);
				const char	*home = home_of(user);
				free(user);
				if (home) {
					text_append(&out, home, strlen(home));
					i = end;
				}
			}

			for (; i < to; ++i) {
				char c = line[i];

				if (*quote == QUOTE_SINGLE) {
					if (c == '\'')	*quote = QUOTE_NONE;
					else			text_append_char(&out, c);
					continue;
				}
				if (c == '\\' && i + 1 < to) {
					// Entre comillas dobles, \ solo escapa $ ` " \ y el salto de línea
					if (*quote == QUOTE_DOUBLE && !strchr("$`\"\\\n", line[i + 1])) text_append_char(&out, c);
					text_append_char(&out, line[++i]);
					continue;
				}
				if (c == '$' && expand) {
					size_t taken = expand_variable(line, i, to, &out);
					if (taken) {
						i += taken - 1;
						continue;
					}
				}
				if (*quote == QUOTE_DOUBLE) {
					if (c == '"')	*quote = QUOTE_NONE;
					else			text_append_char(&out, c);
					continue;
				}

				if (c == '\'')		*quote = QUOTE_SINGLE;
				else if (c == '"')	*quote = QUOTE_DOUBLE;
				else				text_append_char(&out, c);
			}

			char *result = text_take(&out);
			if (!result) result = ft_strdup("");
			return (result);
		}

	#pragma endregion

#pragma endregion

#pragma region "Command Context"

	#pragma region "Fallback"

		// Si el lexer no puede con el texto, se mira el último carácter que no es blanco
		static void guess_context(const char *line, size_t from, size_t to, t_command_context *context) {
			while (to > from && (line[to - 1] == ' ' || line[to - 1] == '\t')) to--;

			context->command_position = (to == from || strchr(";&|(\n{", line[to - 1]));
			context->redirect_target = (to > from && strchr("<>", line[to - 1]));
		}

	#pragma endregion

	#pragma region "Lex"

		// Pasa por el lexer el texto de la orden hasta el principio de la palabra. Los avisos de
		// los heredocs sin cuerpo no deben salir en la pantalla, así que stderr va a /dev/null
		static void lex_command(const char *line, size_t from, size_t to, t_command_context *context) {
			t_lexer	lexer;
			int		saved_stderr = dup(STDERR_FILENO);
			int		null_fd = open("/dev/null", O_WRONLY);
			int		error = 0;

			if (null_fd >= 0) {
				dup2(null_fd, STDERR_FILENO);
				close(null_fd);
			}

			// El salto de línea que el lexer pone al final no lo ha escrito el usuario
			size_t end = to;
			while (end > from && (line[end - 1] == ' ' || line[end - 1] == '\t')) end--;
			int real_newline = (end > from && line[end - 1] == '\n');

			lexer_init(&lexer, ft_strndup(line + from, to - from), NULL, NULL, 1);
			while (1) {
				int			at_command = (lexer.command_position && !lexer.redirect_target);
				int			saved_position = lexer.command_position;
				int			saved_redirect = lexer.redirect_target;
				t_token		*token = lexer_next(&lexer);
				t_token_type type = token->type;

				if (type == TOKEN_WORD) {
					if (at_command && !(token->flags & TOKEN_FLAG_ASSIGNMENT)) {
						free(context->command);
						context->command = ft_strdup(token->text);
					}
					free(context->previous);
					context->previous = ft_strdup(token->text);
				}
				if (type == TOKEN_NEWLINE && !real_newline) {
					lexer.command_position = saved_position;
					lexer.redirect_target = saved_redirect;
				}
				token_free(token);

				if (type == TOKEN_ERROR) error = 1;
				if (type == TOKEN_EOF || type == TOKEN_ERROR) break;
				if (type == TOKEN_NEWLINE && !real_newline) break;
				if (lexer.command_position && !lexer.redirect_target) {
					free(context->command);
					context->command = NULL;
				}
			}

			context->command_position = (lexer.command_position && !lexer.redirect_target);
			context->redirect_target = lexer.redirect_target;
			lexer_free(&lexer);

			if (saved_stderr >= 0) {
				dup2(saved_stderr, STDERR_FILENO);
				close(saved_stderr);
			}
			if (error) guess_context(line, from, to, context);
		}

	#pragma endregion

#pragma endregion

#pragma region "Kind"

	#pragma region "Builtin Arguments"

		// Los argumentos de algunos builtins son de un tipo concreto
		static int builtin_argument(const t_command_context *context, const char *word, t_complete_kind *kind) {
			static const struct { const char *names; t_complete_kind kind; } rules[] = {
				{ " cd pushd ",										COMPLETE_DIRECTORY },
				{ " unset export readonly declare typeset local ",	COMPLETE_VARIABLE_NAME },
				{ " alias unalias ",								COMPLETE_ALIAS },
				{ " help enable builtin ",							COMPLETE_BUILTIN },
				{ " type command hash ",							COMPLETE_COMMAND },
				{ " shopt ",										COMPLETE_SHOPT_OPTION },
			};
			const char *command = context->command;

			if (!command) return (0);
			if (*word == '-' && builtin_find(command)) {
				*kind = COMPLETE_BUILTIN_OPTION;
				return (1);
			}
			if (!strcmp(command, "set") && context->previous && (!strcmp(context->previous, "-o") || !strcmp(context->previous, "+o"))) {
				*kind = COMPLETE_SET_OPTION;
				return (1);
			}

			size_t	len = strlen(command);
			char	*padded = malloc(len + 3);
			if (!padded) return (0);
			padded[0] = ' ';
			memcpy(padded + 1, command, len);
			padded[len + 1] = ' ';
			padded[len + 2] = '\0';

			for (size_t i = 0; i < sizeof(rules) / sizeof(rules[0]); ++i) {
				if (strstr(rules[i].names, padded)) {
					*kind = rules[i].kind;
					free(padded);
					return (1);
				}
			}
			free(padded);
			return (0);
		}

	#pragma endregion

	#pragma region "Assignment"

		// nombre= al principio de la palabra: el valor se completa como un fichero
		static size_t assignment_value(const char *line, size_t from, size_t to) {
			size_t i = from;

			if (i >= to || !(isalpha((unsigned char)line[i]) || line[i] == '_')) return (0);
			while (i < to && name_char((unsigned char)line[i])) i++;
			if (i < to && line[i] == '+') i++;
			if (i < to && line[i] == '=') return (i + 1);
			return (0);
		}

	#pragma endregion

	#pragma region "Directory Expansion"

		// direxpand, como bash_directory_completion_hook: si el directorio escrito lleva $ o `, o
		// es relativo y cambia al quitar . y .., en la línea pasa a ser el directorio expandido,
		// absoluto y sin . ni .. (si existe). Con dirspell, uno que no existe se corrige
		static void directory_rewrite(const char *line, size_t word_start, size_t start, t_completion *completion) {
			const char	*dir = completion->directory;
			char		*raw = ft_strndup(line + word_start, start - word_start);
			int			replace = (raw && strpbrk(raw, "$`") && strcmp(raw, dir));
			char		*target = NULL;
			free(raw);

			if (dir[0] != '.' || dir[1]) {
				char *absolute = (dir[0] == '/') ? ft_strdup(dir) : ft_strjoin_sep(shell.dirs.cwd, "/", dir, J_FREE_NONE);
				char *canonical = (absolute) ? resolve_path(absolute) : NULL;
				if (canonical && !is_directory(canonical)) {
					free(canonical);
					canonical = NULL;
				}
				if (!canonical && absolute && shell.options.dirspell) {
					char *corrected = correct_path(absolute);
					if (corrected) canonical = resolve_path(corrected);
					if (canonical && !is_directory(canonical)) {
						free(canonical);
						canonical = NULL;
					}
					if (canonical) replace = 1;
					free(corrected);
				}
				if (canonical && strlen(canonical) > 1) canonical = ft_strjoin(canonical, "/", J_FREE_VAL_1);
				if (canonical && dir[0] != '/' && dir[0] != '.' && strcmp(absolute, canonical)) replace = 1;
				free(absolute);
				target = canonical;
			}
			if (!replace) return (free(target));

			if (!target) target = ft_strdup(dir);
			if (!target) return;
			free(completion->directory);
			completion->directory = ft_strdup(target);
			completion->rewrite = target;
			completion->start = word_start;
			completion->start_quote = QUOTE_NONE;
			completion->word_start = 1;
		}

	#pragma endregion

	#pragma region "Path"

		// Ficheros: se sustituye solo lo que va detrás de la última /. Lo de delante es el
		// directorio en el que se busca, sin comillas y con ~ y las variables expandidas
		static void path_completion(const char *line, size_t word_start, size_t cursor, t_completion *completion) {
			size_t start = word_start;

			for (size_t i = word_start; i < cursor; ++i)
				if (line[i] == '/') start = i + 1;

			t_quote quote = QUOTE_NONE;
			if (start > word_start) completion->directory = unquote(line, word_start, start, &quote, 1);
			completion->start_quote = quote;
			completion->prefix = unquote(line, start, cursor, &quote, 0);
			completion->end_quote = quote;
			completion->start = start;
			completion->word_start = (start == word_start);
			if (shell.options.direxpand && completion->directory && quote == QUOTE_NONE) directory_rewrite(line, word_start, start, completion);
		}

	#pragma endregion

	#pragma region "Glob"

		// La palabra como patrón, para completar con comodines como bash: solo si no lleva
		// comillas, $, ` ni ~ y tiene algún comodín sin escapar. Las \ se quedan como escapes
		static char *glob_word(const char *line, size_t from, size_t to) {
			t_text out = {0};

			if (from < to && line[from] == '~') return (NULL);
			for (size_t i = from; i < to; ++i) {
				char c = line[i];

				if (c == '\'' || c == '"' || c == '$' || c == '`') {
					text_free(&out);
					return (NULL);
				}
				text_append_char(&out, c);
				if (c == '\\' && i + 1 < to) text_append_char(&out, line[++i]);
			}

			char *pattern = text_take(&out);
			if (pattern && pattern_has_magic(pattern, shell.options.extglob)) return (pattern);
			free(pattern);
			return (NULL);
		}

	#pragma endregion

	#pragma region "Word"

		// La palabra normal: comando, argumento o destino de una redirección
		static int word_completion(const char *line, size_t word_start, size_t cursor, const t_command_context *context, t_completion *completion) {
			char		*word = ft_strndup(line + word_start, cursor - word_start);
			int			has_slash = (strchr(word, '/') != NULL);
			t_complete_kind	kind = COMPLETE_FILE;

			// Con no_empty_cmd_completion, el nombre de una orden no se completa si está vacío
			if (context->command_position && word_start == cursor && shell.options.no_empty_cmd_completion) {
				free(word);
				return (0);
			}
			if (context->command_position) {
				size_t value = assignment_value(line, word_start, cursor);
				if (value) {
					free(word);
					path_completion(line, value, cursor, completion);
					completion->kind = COMPLETE_FILE;
					return (1);
				}
				kind = COMPLETE_COMMAND;
				if (has_slash) kind = COMPLETE_EXECUTABLE;
			}
			else if (!context->redirect_target) builtin_argument(context, word, &kind);
			free(word);

			completion->kind = kind;
			if (kind == COMPLETE_FILE || kind == COMPLETE_EXECUTABLE || kind == COMPLETE_DIRECTORY) {
				path_completion(line, word_start, cursor, completion);
				if (kind != COMPLETE_EXECUTABLE) {
					completion->glob = glob_word(line, word_start, cursor);
					completion->glob_start = word_start;
				}
				return (1);
			}

			// Los nombres no llevan directorio: la palabra entera, sin comillas
			t_quote quote = QUOTE_NONE;
			completion->start = word_start;
			completion->word_start = 1;
			completion->prefix = unquote(line, word_start, cursor, &quote, 0);
			completion->end_quote = quote;
			return (1);
		}

	#pragma endregion

#pragma endregion

#pragma region "Hostname"

	// Con hostcomplete, como readline con @ en COMP_WORDBREAKS y en rl_special_prefixes: el texto
	// empieza en la última @ sin comillas ni \ de la palabra, si no hay otro separador detrás, o
	// en una @ al principio de la palabra. Solo si alguna máquina empieza por él: si no, se
	// completa la palabra entera (bash completa ficheros solo con lo de detrás de la @)
	static int hostname_completion(const char *line, size_t word_start, size_t cursor, t_quote quote_at_cursor, t_completion *completion) {
		if (!shell.options.hostcomplete || quote_at_cursor != QUOTE_NONE) return (0);

		const char	*breaks = completion_word_breaks();
		size_t		at = SIZE_MAX;
		t_quote		quote = QUOTE_NONE;
		for (size_t i = word_start; i < cursor; ++i) {
			char c = line[i];

			if (quote == QUOTE_SINGLE) {
				if (c == '\'') quote = QUOTE_NONE;
				continue;
			}
			if (c == '\\') {
				i++;
				continue;
			}
			if (quote == QUOTE_DOUBLE) {
				if (c == '"') quote = QUOTE_NONE;
				continue;
			}
			if (c == '\'')			quote = QUOTE_SINGLE;
			else if (c == '"')		quote = QUOTE_DOUBLE;
			else if (c == '@' && (i == word_start || strchr(breaks, c))) at = i;
			else if (strchr(breaks, c)) at = SIZE_MAX;
		}
		if (at == SIZE_MAX) return (0);

		t_matches hosts;
		completion->kind = COMPLETE_HOSTNAME;
		completion->prefix = ft_strndup(line + at, cursor - at);
		matches_collect(completion, &hosts);
		size_t found = hosts.count;
		matches_free(&hosts);
		if (!found) {
			free(completion->prefix);
			completion->prefix = NULL;
			completion->kind = COMPLETE_COMMAND;
			return (0);
		}
		completion->start = at;
		completion->word_start = (at == word_start);
		return (1);
	}

#pragma endregion

#pragma region "Context"

	#pragma region "Free"

		void completion_free(t_completion *completion) {
			free(completion->prefix);
			free(completion->directory);
			free(completion->command);
			free(completion->glob);
			free(completion->rewrite);
			memset(completion, 0, sizeof(*completion));
		}

	#pragma endregion

	#pragma region "Context"

		// Decide qué se completa con el cursor en cursor. Devuelve 0 si no se puede completar nada
		int completion_context(const char *line, size_t cursor, t_completion *completion) {
			t_scan scan;

			memset(completion, 0, sizeof(*completion));
			scan_line(line, cursor, &scan);

			// ${nombre
			if (frame_top(&scan, FRAME_BRACE)) {
				size_t start = scan.frames[scan.depth - 1].start;
				for (size_t i = start; i < cursor; ++i)
					if (!name_char((unsigned char)line[i])) return (0);
				completion->kind = COMPLETE_BRACE;
				completion->start = start;
				completion->prefix = ft_strndup(line + start, cursor - start);
				completion->end_quote = scan.frames[scan.depth - 1].quote;
				return (1);
			}

			// $nombre
			if (scan.dollar != SIZE_MAX && scan.quote != QUOTE_SINGLE) {
				completion->kind = COMPLETE_VARIABLE;
				completion->start = scan.dollar;
				completion->prefix = ft_strndup(line + scan.dollar, cursor - scan.dollar);
				completion->end_quote = scan.quote;
				return (1);
			}

			// ~usuario
			size_t word_start = scan.word_start;
			if (scan.quote == QUOTE_NONE && word_start < cursor && line[word_start] == '~') {
				int user = 1;
				for (size_t i = word_start + 1; i < cursor; ++i)
					if (line[i] == '/' || !(name_char((unsigned char)line[i]) || line[i] == '-' || line[i] == '.')) user = 0;
				if (user) {
					completion->kind = COMPLETE_USER;
					completion->start = word_start + 1;
					completion->prefix = ft_strndup(line + word_start + 1, cursor - word_start - 1);
					return (1);
				}
			}

			// @máquina
			if (hostname_completion(line, word_start, cursor, scan.quote, completion)) return (1);

			t_command_context context = {0};
			lex_command(line, command_start(&scan), word_start, &context);
			int found = word_completion(line, word_start, cursor, &context, completion);
			completion->command = context.command;
			free(context.previous);
			return (found);
		}

	#pragma endregion

#pragma endregion
