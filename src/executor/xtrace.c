#pragma region "Includes"

	#include "executor/xtrace.h"
	#include "terminal/readinput/prompt.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <ctype.h>
	#include <errno.h>
	#include <fcntl.h>
	#include <stdlib.h>
	#include <string.h>
	#include <unistd.h>

#pragma endregion

// set -x como bash: las órdenes se escriben antes de ejecutarlas, ya expandidas, con PS4 delante.
// El primer carácter de PS4 se repite por cada nivel de eval, . o sustitución de comandos

#pragma region "Variables"

	static int g_held = -1;		// el destino reservado antes de las redirecciones, o -1

#pragma endregion

#pragma region "Active"

	int xtrace_active(void) {
		return (shell.options.xtrace);
	}

#pragma endregion

#pragma region "Quote"

	// Como sh_contains_shell_metas de bash
	static int has_shell_metas(const char *text) {
		for (const char *c = text; *c; ++c) {
			if (strchr(" \t\n'\"\\|&;()<>!{}*[?]^$`", *c)) return (1);
			if (*c == '~' && (c == text || c[-1] == '=' || c[-1] == ':')) return (1);
			if (*c == '#' && c == text) return (1);
		}
		return (0);
	}

	// Como sh_single_quote: entre comillas simples, con '\'' para las que lleva
	static void append_single(t_text *out, const char *text) {
		if (text[0] == '\'' && !text[1]) {
			text_append(out, "\\'", 2);
			return;
		}

		text_append_char(out, '\'');
		for (const char *c = text; *c; ++c) {
			if (*c == '\'')	text_append(out, "'\\''", 4);
			else			text_append_char(out, *c);
		}
		text_append_char(out, '\'');
	}

	// Una palabra como xtrace_print_word_list: '' vacía, entre comillas simples si tiene algo
	// especial para el shell, $'...' si no se puede imprimir y si no, tal cual
	void xtrace_append_word(t_text *out, const char *word) {
		if (!*word)						text_append(out, "''", 2);
		else if (has_shell_metas(word))	append_single(out, word);
		else if (ansic_shouldquote(word))	ansic_quote(word, out);
		else							text_append(out, word, strlen(word));
	}

#pragma endregion

#pragma region "Output"

	// PS4 expandido con el primer carácter repetido por nivel. Sin PS4, nada
	static void append_prefix(t_text *out) {
		// Como bash, sin -x mientras se expande: un $(...) en PS4 no se traza a sí mismo
		int xtrace = shell.options.xtrace;
		shell.options.xtrace = 0;
		char *ps4 = prompt_expand("PS4", 0);
		shell.options.xtrace = xtrace;
		if (!ps4) return;

		if (*ps4) {
			for (int level = 1; level < shell.indirection + 1 && level < 100; ++level) text_append_char(out, *ps4);
			text_append(out, ps4, strlen(ps4));
		}
		free(ps4);
	}

	// Al asignar BASH_XTRACEFD, como sv_xtracefd: un número que no es un descriptor abierto avisa
	void xtrace_fd_check(const char *value) {
		if (!value || !*value) return;

		char *end = NULL;
		errno = 0;
		long fd = strtol(value, &end, 10);
		if (!*end && !errno && fd >= 0 && fd <= INT_MAX && fcntl((int)fd, F_GETFD) != -1) return;
		error_print("BASH_XTRACEFD: %s: invalid value for trace file descriptor", value);
	}

	// BASH_XTRACEFD si es un descriptor abierto, y si no, la salida de errores
	static int output_fd(void) {
		if (g_held >= 0) return (g_held);

		const char *value = variable_scalar_get(shell.env, "BASH_XTRACEFD");
		if (!value || !*value) return (STDERR_FILENO);

		char *end = NULL;
		long fd = strtol(value, &end, 10);
		if (*end || fd < 0 || fd > INT_MAX || fcntl((int)fd, F_GETFD) == -1) return (STDERR_FILENO);
		return ((int)fd);
	}

	// La línea entera de una vez
	static void flush_line(t_text *out) {
		text_append_char(out, '\n');
		write_all(output_fd(), out->value, out->len);
		text_free(out);
	}

#pragma endregion

#pragma region "Hold"

	// Como bash, la traza de una orden (sus asignaciones y sus palabras) sale antes de aplicar
	// sus redirecciones: x=1 orden 2>/dev/null se ve. Se reserva una copia del destino mientras
	void xtrace_hold(t_xtrace_hold *hold) {
		hold->fd = -1;
		hold->previous = g_held;
		if (!xtrace_active()) return;

		hold->fd = fcntl(output_fd(), F_DUPFD_CLOEXEC, FD_INTERNAL_MIN);
		if (hold->fd < 0) return;
		fd_guard_push(&hold->guard, &hold->fd);
		g_held = hold->fd;
	}

	void xtrace_release(t_xtrace_hold *hold) {
		g_held = hold->previous;
		if (hold->fd < 0) return;
		fd_guard_pop(&hold->guard);
		close(hold->fd);
		hold->fd = -1;
	}

#pragma endregion

#pragma region "Trace"

	// Una orden simple: sus palabras ya expandidas
	void xtrace_words(int argc, char **argv) {
		if (!xtrace_active() || argc <= 0) return;

		t_text out = {0};
		append_prefix(&out);
		for (int i = 0; i < argc; ++i) {
			if (i) text_append_char(&out, ' ');
			xtrace_append_word(&out, argv[i]);
		}
		flush_line(&out);
	}

	// Una asignación ya expandida, nombre=valor, como xtrace_print_assignment. Una lista
	// (nombre=(...)) va tal cual se escribió
	void xtrace_assignment(const char *text, int compound) {
		if (!xtrace_active() || !text) return;

		t_text out = {0};
		append_prefix(&out);

		const char *equal = strchr(text, '=');
		if (compound || !equal) text_append(&out, text, strlen(text));
		else {
			text_append(&out, text, (size_t)(equal - text) + 1);
			const char *value = equal + 1;
			if (!*value)							;
			else if (has_shell_metas(value))		append_single(&out, value);
			else if (ansic_shouldquote(value))		ansic_quote(value, &out);
			else									text_append(&out, value, strlen(value));
		}
		flush_line(&out);
	}

	// Un texto que la traza se queda y libera. Mientras se expande PS4, que puede crear hijos,
	// está en la pila de limpieza
	void xtrace_owned(char *text) {
		if (!xtrace_active() || !text) return (free(text));

		t_cleanup cleanup;
		cleanup_push(&cleanup, free, text);
		t_text out = {0};
		append_prefix(&out);
		cleanup_pop(&cleanup);
		text_append(&out, text, strlen(text));
		free(text);
		flush_line(&out);
	}

	// Un texto ya preparado, como la cabecera de un for o un (( ))
	void xtrace_text(const char *prefix, const char *text, const char *suffix) {
		if (!xtrace_active()) return;

		t_text out = {0};
		append_prefix(&out);
		if (prefix) text_append(&out, prefix, strlen(prefix));
		if (text)	text_append(&out, text, strlen(text));
		if (suffix) text_append(&out, suffix, strlen(suffix));
		flush_line(&out);
	}

	// nombre=..., nombre+=... o nombre[i]=...: el largo del nombre, o 0 si no es una asignación
	static size_t assignment_name(const char *word) {
		size_t i = 0;
		if (!(isalpha((unsigned char)word[0]) || word[0] == '_')) return (0);
		while (isalnum((unsigned char)word[i]) || word[i] == '_') i++;
		size_t name = i;
		if (word[i] == '[') {
			const char *close = strchr(word + i, ']');
			if (!close) return (0);
			i = (size_t)(close - word) + 1;
		}
		if (word[i] == '+') i++;
		if (word[i] != '=') return (0);
		return (name);
	}

	// declare, typeset, local, export y readonly como bash: una lista nombre=(...) se escribe
	// antes como asignación y en la orden queda el nombre; con export y readonly, cada
	// nombre=valor se escribe además como asignación después de la orden
	void xtrace_declaration(int argc, char **argv) {
		if (!xtrace_active() || argc <= 0) return;

		int assigns = (!strcmp(argv[0], "export") || !strcmp(argv[0], "readonly"));
		t_text out = {0};

		for (int i = 1; i < argc; ++i) {
			size_t		name = assignment_name(argv[i]);
			const char	*equal = (name) ? strchr(argv[i], '=') : NULL;
			if (equal && equal[1] == '(' && argv[i][strlen(argv[i]) - 1] == ')') xtrace_assignment(argv[i], 1);
		}

		append_prefix(&out);
		for (int i = 0; i < argc; ++i) {
			if (i) text_append_char(&out, ' ');
			size_t		name = (i) ? assignment_name(argv[i]) : 0;
			const char	*equal = (name) ? strchr(argv[i], '=') : NULL;
			if (equal && equal[1] == '(' && argv[i][strlen(argv[i]) - 1] == ')') {
				text_append(&out, argv[i], name);
				continue;
			}
			xtrace_append_word(&out, argv[i]);
		}
		flush_line(&out);

		for (int i = 1; assigns && i < argc; ++i) {
			size_t		name = assignment_name(argv[i]);
			const char	*equal = (name) ? strchr(argv[i], '=') : NULL;
			if (equal && !(equal[1] == '(' && argv[i][strlen(argv[i]) - 1] == ')')) xtrace_assignment(argv[i], 0);
		}
	}

#pragma endregion
