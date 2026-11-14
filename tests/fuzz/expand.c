// Fuzzing de las expansiones, la aritmética y los patrones con libFuzzer. Se compila con
// make fuzz y se lanza con tests/fuzz/run.sh expand. Sustituye a main.c: enlaza todos los
// objetos del shell salvo ese, compilados con SH42_FUZZ, que deja las sustituciones de
// comandos y de procesos sin ejecutar nada (dan vacío y /dev/null).
//
// El primer byte de cada entrada elige el contexto y las opciones, y el resto es el texto:
//		bits 0-2	0 = argumentos: cada línea es una palabra, con llaves, división y rutas
//					1 = asignación: cada línea es el valor de x=..., con la tilde tras = y :
//					2 = entre comillas dobles, 3 = cuerpo de un heredoc
//					4 = expresión aritmética, como $(( ))
//					5 = patrón: la primera línea es el patrón y las demás, cadenas que comparar
//					6 = patrón de case: la primera línea se expande como patrón
//					7 = destino de una redirección
//		bit 3		extglob
//		bit 4		set -u
//		bit 5		IFS=':' en vez del de siempre
//		bit 6		rutas: nullglob y dotglob, o noglob si la línea lleva /
//		bit 7		nocaseglob y nocasematch
//
// Antes de cada entrada, las variables vuelven a ser las de PRESET: escalares con blancos,
// arrays con huecos, un asociativo, referencias y atributos. Las rutas se buscan en un
// directorio temporal con unos pocos ficheros. ASan, UBSan y LeakSanitizer comprueban cada
// entrada por separado

#pragma region "Includes"

	#include "expansion/expansion.h"
	#include "expansion/pattern.h"
	#include "internal/shell.h"
	#include "parser/lexer.h"
	#include "terminal/input.h"

	#include <locale.h>
	#include <stdint.h>
	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>
	#include <limits.h>
	#include <sys/stat.h>
	#include <unistd.h>

#pragma endregion

#pragma region "Variables"

	typedef enum e_fuzz_context {
		FUZZ_ARGV,
		FUZZ_ASSIGNMENT,
		FUZZ_DOUBLE,
		FUZZ_HEREDOC,
		FUZZ_ARITHMETIC,
		FUZZ_MATCH,
		FUZZ_CASE,
		FUZZ_TARGET
	} t_fuzz_context;

	// El entorno es siempre el mismo, para que una entrada dé lo mismo en cada ejecución
	static const char *g_environment[] = {
		"PATH=", "HOME=/home/fuzz", "LC_ALL=C.UTF-8", "TERM=dumb", "USER=fuzz", NULL
	};

	static const char g_preset[] =
		"s='a b  c'; e=; n=42; f=-3; w=$'x\\ty\\nz'; p='*.c'; q='[ab]?'; g='@(a|b)'\n"
		"a=(uno 'dos tres' '' [10]=diez [12]='*'); declare -A h=([k]=v [' sp ']=x ['*']=star [0]=cero)\n"
		"declare -n r=a; declare -n re='a[1]'; declare -n rh=h; declare -i i=7; declare -l lo=ABC\n"
		"declare -u up=abc; declare -a vacio; declare -A hvacio; m=$'\\xff\\xfe'; uni='ñandú'\n"
		"set -- uno 'dos  tres' '' '*' -x\n";

	static char g_directory[64];

#pragma endregion

#pragma region "Setup"

	#pragma region "Directory"

		// Unos ficheros para que las rutas tengan algo que encontrar, también ocultos y con blancos
		static void prepare_directory(void) {
			static const char *files[] = { "a.c", "b.c", "ab", ".oculto", "con blanco", "Mayus.C", "d/x.c", "d/e/y.c", NULL };

			strcpy(g_directory, "/tmp/42sh-fuzz-XXXXXX");
			if (!mkdtemp(g_directory) || chdir(g_directory)) return;
			mkdir("d", 0700);
			mkdir("d/e", 0700);
			for (int i = 0; files[i]; ++i) {
				FILE *file = fopen(files[i], "w");
				if (file) fclose(file);
			}
		}

	#pragma endregion

	#pragma region "State"

		// Variables, posicionales y errores como al principio. Lo que haya asignado la entrada
		// anterior (${x:=...}, ((x=1)), a[5]=...) desaparece
		static void reset_state(void) {
			shell.error = 0;
			shell.exit = 0;
			shell.discard = DISCARD_NONE;
			variable_clear(shell.env);
			variable_initialize(shell.env, g_environment);

			option_set("noexec", 0, O_SET);
			run_string(g_preset, SOURCE_ARGUMENT);
			option_set("noexec", 1, O_SET);
			shell.error = 0;
			shell.exit = 0;
			shell.discard = DISCARD_NONE;
		}

		static void set_options(int flags, const char *text) {
			int globbing = (flags & 0x40) != 0;
			int casefold = (flags & 0x80) != 0;

			option_set("extglob", (flags & 0x08) != 0, O_SHOPT);
			option_set("nounset", (flags & 0x10) != 0, O_SET);
			option_set("nullglob", globbing, O_SHOPT);
			option_set("dotglob", globbing, O_SHOPT);
			option_set("nocaseglob", casefold, O_SHOPT);
			option_set("nocasematch", casefold, O_SHOPT);
			// Una ruta absoluta o con ** podría recorrer el disco entero
			option_set("noglob", !globbing || strchr(text, '/') != NULL, O_SET);
			if (flags & 0x20) variable_scalar_set(shell.env, "IFS", ":", 0, 0, 0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Words"

	// Cada línea es una palabra, leída como las de una orden pero con los blancos como texto.
	// Devuelve NULL si alguna no se puede leer, como unas comillas sin cerrar
	static t_word *make_words(char *text) {
		t_word	*head = NULL;
		t_word	**tail = &head;
		char	*line = text;

		while (line) {
			char *newline = strchr(line, '\n');
			if (newline) *newline = '\0';

			int		error = 0;
			t_part	*parts = lex_segments(line, strlen(line), SEGMENT_WORD, &error);
			t_word	*word = calloc(1, sizeof(t_word));
			char	*copy = strdup(line);
			if (error || !word || !copy) {
				part_free(parts);
				free(word);
				free(copy);
				word_free(head);
				return (NULL);
			}
			word->text = copy;
			word->parts = parts;
			if (strpbrk(line, "'\"\\")) word->flags = TOKEN_FLAG_QUOTED;
			*tail = word;
			tail = &word->next;

			line = NULL;
			if (newline) line = newline + 1;
		}
		return (head);
	}

#pragma endregion

#pragma region "Contexts"

	#pragma region "Argv"

		static void fuzz_argv(char *text) {
			t_word *words = make_words(text);
			if (!words) return;

			int		argc = 0;
			char	**argv = expand_argv(words, &argc);
			if (argv) {
				for (int i = 0; i < argc; ++i) free(argv[i]);
				free(argv);
			}
			word_free(words);
		}

	#pragma endregion

	#pragma region "Each Word"

		// Cada palabra por separado en un contexto de un solo campo
		static void fuzz_each(char *text, t_fuzz_context context) {
			t_word *words = make_words(text);
			if (!words) return;

			for (t_word *word = words; word && !shell.exit; word = word->next) {
				char	*value = NULL;
				int		ambiguous = 0;

				if (context == FUZZ_ASSIGNMENT)	value = expand_assignment(word);
				else if (context == FUZZ_CASE)	value = expand_pattern(word);
				else							value = expand_target(word, &ambiguous);

				// El patrón de case se compara con el nombre de una variable, como haría case
				if (value && context == FUZZ_CASE) pattern_match(value, "dos tres", PATTERN_EXTGLOB);
				free(value);
				shell.discard = DISCARD_NONE;
			}
			word_free(words);
		}

	#pragma endregion

	#pragma region "Text"

		static void fuzz_text(const char *text, t_fuzz_context context) {
			char *value = NULL;

			if (context == FUZZ_DOUBLE)	value = expand_text(text, strlen(text), SEGMENT_DOUBLE, 0);
			else						value = expand_heredoc(text);
			free(value);
		}

	#pragma endregion

	#pragma region "Arithmetic"

		// Como $(( )): primero se expande el texto y después se evalúa
		static void fuzz_arithmetic(const char *text) {
			long value = 0;

			arith_expand(text, strlen(text), NULL, &value);
		}

	#pragma endregion

	#pragma region "Match"

		// La primera línea es el patrón; cada una de las demás se compara entera y por trozos
		static void fuzz_match(char *text, int flags) {
			char *subjects = strchr(text, '\n');
			if (subjects) *subjects++ = '\0';

			int pattern_flags = 0;
			if (flags & 0x08) pattern_flags |= PATTERN_EXTGLOB;
			if (flags & 0x80) pattern_flags |= PATTERN_CASEFOLD;

			t_pattern *pattern = pattern_compile(text, pattern_flags);
			if (!pattern) return;

			while (subjects) {
				char *next = strchr(subjects, '\n');
				if (next) *next++ = '\0';

				size_t len = strlen(subjects);
				pattern_test(pattern, subjects, len);

				t_subject subject;
				if (!subject_init(&subject, subjects, len)) {
					pattern_test_range(pattern, &subject, 0, subject.len);
					if (subject.len) pattern_test_range(pattern, &subject, 1, subject.len);
					if (subject.len > 1) pattern_test_range(pattern, &subject, 0, subject.len / 2);
					subject_free(&subject);
				}
				subjects = next;
			}
			pattern_free(pattern);
		}

	#pragma endregion

#pragma endregion

#pragma region "libFuzzer"

	#pragma region "Initialize"

		// Las rutas de los argumentos (el corpus, un caso que reproducir) pasan a ser absolutas
		// antes de cambiar al directorio de las rutas. Las cadenas viven hasta el final
		static void absolute_arguments(int argc, char **argv) {
			for (int i = 1; i < argc; ++i) {
				if (argv[i][0] == '-' || argv[i][0] == '/') continue;
				char *path = realpath(argv[i], NULL);
				if (path) argv[i] = path;
			}
		}

		int LLVMFuzzerInitialize(int *argc, char ***argv) {
			absolute_arguments(*argc, *argv);
			setlocale(LC_ALL, "C.UTF-8");
			initialize((const char **)*argv, g_environment);
			// Sin startup_parse: el modo y el nombre de los mensajes se ponen a mano
			shell.mode = MD_ARGUMENT;
			shell.message_name = shell.name;
			option_set("noexec", 1, O_SET);
			prepare_directory();
			return (0);
		}

	#pragma endregion

	#pragma region "Test One Input"

		int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
			if (!size) return (0);

			int		flags = data[0];
			char	*text = malloc(size);
			if (!text) return (0);

			memcpy(text, data + 1, size - 1);
			text[size - 1] = '\0';

			reset_state();
			set_options(flags, text);

			t_fuzz_context context = flags & 7;
			switch (context) {
				case FUZZ_ARGV:			fuzz_argv(text);				break;
				case FUZZ_ASSIGNMENT:
				case FUZZ_CASE:
				case FUZZ_TARGET:		fuzz_each(text, context);		break;
				case FUZZ_DOUBLE:
				case FUZZ_HEREDOC:		fuzz_text(text, context);		break;
				case FUZZ_ARITHMETIC:	fuzz_arithmetic(text);			break;
				case FUZZ_MATCH:		fuzz_match(text, flags);		break;
			}

			free(text);
			return (0);
		}

	#pragma endregion

#pragma endregion
