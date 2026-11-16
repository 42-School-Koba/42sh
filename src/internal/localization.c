#pragma region "Includes"

	#include "internal/localization.h"
	#include "internal/error.h"
	#include "internal/shell.h"
	#include "parser/lexer.h"
	#include "utils/utils.h"

	#include <errno.h>
	#include <libintl.h>
	#include <locale.h>
	#include <string.h>

#pragma endregion

// Las variables de locale, como set_locale_var de bash: LC_ALL, LC_CTYPE, LC_COLLATE,
// LC_MESSAGES, LC_NUMERIC, LC_TIME y LANG cambian el locale del shell al asignarlas o quitarlas,
// con LC_ALL por encima de las demás y LANG por debajo. TEXTDOMAIN y TEXTDOMAINDIR dicen dónde
// buscar la traducción de $"...", que hace locale_translate con gettext

#pragma region "Value"

	static const char *value_of(const char *name) {
		const char *value = variable_scalar_get(shell.env, name);
		shell.error = 0;
		return ((value) ? value : "");
	}

	// El valor de una categoría, como get_locale_var: LC_ALL, la propia o LANG
	static const char *locale_var(const char *name) {
		const char *value = value_of("LC_ALL");

		if (!*value) value = value_of(name);
		if (!*value) value = value_of("LANG");
		return (value);
	}

#pragma endregion

#pragma region "Set"

	static const struct { const char *name; int category; } g_categories[] = {
		{ "LC_CTYPE", LC_CTYPE }, { "LC_COLLATE", LC_COLLATE }, { "LC_MESSAGES", LC_MESSAGES },
		{ "LC_NUMERIC", LC_NUMERIC }, { "LC_TIME", LC_TIME }, { NULL, 0 }
	};

	// Sin valor, el locale por defecto, que sin variables de entorno es C
	static char *locale_set(int category, const char *value) {
		return (setlocale(category, (*value) ? value : "C"));
	}

	static int g_quiet;

	// Ocultar y volver a poner una asignación temporal para sus redirecciones no avisa otra vez
	void locale_quiet(int quiet) {
		g_quiet = quiet;
	}

	static void locale_warning(const char *name, const char *value, int error) {
		if (g_quiet) return;
		if (error)	error_print("warning: setlocale: %s: cannot change locale (%s): %s", name, value, strerror(error));
		else		error_print("warning: setlocale: %s: cannot change locale (%s)", name, value);
	}

	// Sin LC_ALL, todo sale de LANG y de cada categoría, sin avisos, como reset_locale_vars
	static void locale_reset(void) {
		if (!locale_set(LC_ALL, value_of("LANG"))) return;
		for (int i = 0; g_categories[i].name; ++i) locale_set(g_categories[i].category, locale_var(g_categories[i].name));
	}

	static void textdomain_bind(void) {
		const char *domain = value_of("TEXTDOMAIN");
		const char *directory = value_of("TEXTDOMAINDIR");

		if (*domain && *directory) bindtextdomain(domain, directory);
	}

	void locale_variable_changed(const char *name) {
		if (!strcmp(name, "TEXTDOMAIN") || !strcmp(name, "TEXTDOMAINDIR")) return (textdomain_bind());

		const char *all = value_of("LC_ALL");
		if (!strcmp(name, "LANG")) {
			if (!*all) locale_reset();
			return;
		}
		if (!strcmp(name, "LC_ALL")) {
			if (!*all) return (locale_reset());
			errno = 0;
			if (!setlocale(LC_ALL, all)) locale_warning(name, all, errno);
			return;
		}
		if (*all) return;

		for (int i = 0; g_categories[i].name; ++i) {
			if (strcmp(name, g_categories[i].name)) continue;
			const char *value = locale_var(name);
			errno = 0;
			if (!locale_set(g_categories[i].category, value)) locale_warning(name, value, errno);
		}
	}

	int locale_variable(const char *name) {
		if (!strcmp(name, "LANG") || !strcmp(name, "LC_ALL") || !strcmp(name, "TEXTDOMAIN") || !strcmp(name, "TEXTDOMAINDIR")) return (1);
		for (int i = 0; g_categories[i].name; ++i)
			if (!strcmp(name, g_categories[i].name)) return (1);
		return (0);
	}

#pragma endregion

#pragma region "Dump"

	// -D y --dump-po-strings: cada $"..." al leerlo, como locale_expand de bash. El formato de
	// gettext lleva el fichero (-c con -c, $0 con la entrada estándar) y la línea donde empieza,
	// y en el texto, " y \ protegidos y cada salto de línea como \n"<salto>"
	void locale_dump(const char *message, int line) {
		if (!shell.startup.dump_po) {
			printf("\"%s\"\n", message);
			fflush(stdout);
			return;
		}

		const char	*name = shell.name;
		t_text		text = {0};
		int			newline = 0;
		if (shell.mode == MD_ARGUMENT)	name = "-c";
		if (shell.mode == MD_FILE)		name = shell.startup.script;

		text_append_char(&text, '"');
		for (const char *c = message; *c; ++c) {
			if (*c == '\n') {
				text_append(&text, "\\n\"\n\"", 5);
				newline = 1;
				continue;
			}
			if (*c == '"' || *c == '\\') text_append_char(&text, '\\');
			text_append_char(&text, *c);
		}
		text_append_char(&text, '"');

		const char *empty = "";
		if (newline) empty = "\"\"\n";
		printf("#: %s:%d\nmsgid %s%s\nmsgstr \"\"\n", name, line, empty, text.value);
		fflush(stdout);
		text_free(&text);
	}

#pragma endregion

#pragma region "Translate"

	// El texto de $"..." traducido, como localetrans de bash: solo con un locale de mensajes que
	// no sea C ni POSIX y con TEXTDOMAIN. Sin traducción, el mismo texto
	char *locale_translate(const char *message) {
		const char *locale = locale_var("LC_MESSAGES");
		const char *domain = value_of("TEXTDOMAIN");

		if (!*message || !*locale || !strcmp(locale, "C") || !strcmp(locale, "POSIX") || !*domain) return (ft_strdup(message));
		return (ft_strdup(dgettext(domain, message)));
	}

	// El texto traducido entre comillas: con noexpand_translation, '...', como sh_single_quote;
	// si no, "..." tal cual, como sh_mkdoublequoted. Dentro de comillas dobles las simples no
	// valen: con noexpand_translation, "..." escapando $ ` " y la barra
	char *locale_quote(const char *text, int in_double) {
		t_text	out = {0};
		int		literal = shell.options.noexpand_translation;

		if (literal && !in_double) {
			text_append_char(&out, '\'');
			for (; *text; ++text) {
				if (*text == '\'')	text_append(&out, "'\\''", 4);
				else				text_append_char(&out, *text);
			}
			text_append_char(&out, '\'');
			return (text_take(&out));
		}

		text_append_char(&out, '"');
		for (; *text; ++text) {
			if (literal && strchr("$`\"\\", *text)) text_append_char(&out, '\\');
			text_append_char(&out, *text);
		}
		text_append_char(&out, '"');
		return (text_take(&out));
	}

#pragma endregion
