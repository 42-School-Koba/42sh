#pragma region "Includes"

	#include "terminal/readinput/prompt.h"
	#include "terminal/readinput/history.h"
	#include "expansion/expansion.h"
	#include "executor/jobs.h"
	#include "executor/function.h"
	#include "parser/lexer.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <limits.h>
	#include <time.h>
	#include <unistd.h>

#pragma endregion

// Los prompts como bash: el valor de PS0, PS1, PS2 o PS4 pasa primero por las secuencias con
// barra (decode_prompt_string) y después, con promptvars, por la expansión de parámetros,
// sustituciones y aritmética, como entre comillas dobles (expand_prompt_string). Lo que sale de
// las secuencias, como el directorio de \w, se protege para que esa expansión no lo toque

#pragma region "Variables"

	// El prompt de 42sh, que es el PS1 por defecto en modo interactivo
	#define PS1_DEFAULT	"\\[\\e[38;2;37;99;235m\\][\\[\\e[38;2;22;163;74m\\]\\u\\[\\e[38;2;37;99;235m\\]]" \
						"\\[\\e[38;2;22;163;74m\\]-\\[\\e[38;2;220;38;38m\\]42\\[\\e[0;33m\\]sh\\[\\e[38;2;37;99;235m\\]> \\[\\e[0m\\]"

	char	*prompt_PS1;			// el prompt principal ya expandido
	char	*prompt_PS2;			// el de las líneas de continuación

#pragma endregion

#pragma region "Decode"

	#pragma region "Quote"

		// Lo que producen las secuencias: con promptvars se protege con una barra lo que la
		// expansión trataría, como sh_backslash_quote_for_double_quotes
		static void append_value(t_text *out, const char *value) {
			int quote = (shell.options.promptvars || shell.options.posix);

			for (; value && *value; ++value) {
				if (quote && strchr("$`\"\\", *value)) text_append_char(out, '\\');
				text_append_char(out, *value);
			}
		}

	#pragma endregion

	#pragma region "Time"

		static void append_time(t_text *out, const char *format) {
			char		buffer[256];
			time_t		now = time(NULL);
			struct tm	local;

			if (!localtime_r(&now, &local)) return;
			size_t len = strftime(buffer, sizeof(buffer), format, &local);
			buffer[len] = '\0';
			append_value(out, buffer);
		}

	#pragma endregion

	#pragma region "Directory"

		// PROMPT_DIRTRIM: solo los últimos N directorios, con ... delante, como trim_pathname
		static void trim_directory(char *name) {
			const char	*value = variable_scalar_get(shell.env, "PROMPT_DIRTRIM");
			long		keep = (value) ? strtol(value, NULL, 10) : 0;
			if (keep <= 0) return;

			char *start = name;
			if (name[0] == '~') {
				while (*start && *start != '/') start++;
				if (*start == '/') start++;
			}
			if (!*start) return;

			long dirs = 0;
			for (char *p = start; *p; ++p) if (*p == '/') dirs++;
			if (dirs < keep) return;

			char *end = start + strlen(start);
			char *tail = end - 1;
			for (; tail > start; --tail) {
				if (*tail == '/') keep--;
				if (!keep) break;
			}
			if (tail == start || tail - start <= 3) return;

			memcpy(start, "...", 3);
			memmove(start + 3, tail, (size_t)(end - tail) + 1);
		}

		// \w y \W: $PWD (o getcwd), con ~ por HOME, como polite_directory_format. \W solo el último
		// nombre, salvo en la raíz o en HOME
		static void append_directory(t_text *out, int basename) {
			char		name[PATH_MAX + 4];
			const char	*pwd = variable_scalar_get(shell.env, "PWD");

			if (pwd)							snprintf(name, sizeof(name), "%s", pwd);
			else if (!getcwd(name, PATH_MAX))	snprintf(name, sizeof(name), ".");

			const char	*home = variable_scalar_get(shell.env, "HOME");
			size_t		home_len = (home) ? strlen(home) : 0;

			if (basename && (!home || strcmp(home, name))) {
				if (strcmp(name, "/") && strcmp(name, "//")) {
					char *slash = strrchr(name, '/');
					if (slash) memmove(name, slash + 1, strlen(slash));
				}
			} else if (home_len > 1 && !strncmp(name, home, home_len) && (!name[home_len] || name[home_len] == '/')) {
				name[0] = '~';
				memmove(name + 1, name + home_len, strlen(name + home_len) + 1);
			}

			if (!basename) trim_directory(name);
			append_value(out, name);
		}

	#pragma endregion

	#pragma region "Host and User"

		static void append_host(t_text *out, int full) {
			char host[256];

			if (gethostname(host, sizeof(host))) snprintf(host, sizeof(host), "??host??");
			host[sizeof(host) - 1] = '\0';
			if (!full) {
				char *dot = strchr(host, '.');
				if (dot) *dot = '\0';
			}
			append_value(out, host);
		}

		static void append_user(t_text *out) {
			// De /etc/passwd y no con getpwuid, que con NSS deja memoria reservada
			t_userinfo *user = get_userinfo_by_id(getuid());
			append_value(out, (user && user->username) ? user->username : "I have no name!");
			free_user(user);
		}

		// \l: el nombre del terminal sin /dev/
		static void append_tty(t_text *out) {
			const char *tty = ttyname(STDIN_FILENO);
			if (!tty) {
				append_value(out, "tty");
				return;
			}
			const char *slash = strrchr(tty, '/');
			append_value(out, (slash) ? slash + 1 : tty);
		}

	#pragma endregion

	#pragma region "Numbers"

		static void append_number(t_text *out, long number) {
			char buffer[32];
			snprintf(buffer, sizeof(buffer), "%ld", number);
			text_append(out, buffer, strlen(buffer));
		}

		// \j: los trabajos que siguen vivos
		static long jobs_alive(void) {
			long count = 0;
			for (t_job *job = jobs_list(); job; job = job->next)
				if (!job->internal && !job_is_done(job)) count++;
			return (count);
		}

	#pragma endregion

	#pragma region "Octal"

		// \nnn: tres octales justos, como read_octal sobre tres caracteres; si no, la barra sola
		static int octal_value(const char *text) {
			int value = 0;
			for (int i = 0; i < 3; ++i) {
				if (text[i] < '0' || text[i] > '7') return (-1);
				value = value * 8 + (text[i] - '0');
			}
			return (value & 0xFF);
		}

	#pragma endregion

	// Como decode_prompt_string de bash. editing: \[ y \] marcan lo que no ocupa columnas en el
	// editor (\001 y \002); sin editor desaparecen
	char *prompt_decode(const char *text, int editing) {
		t_text out = {0};

		for (const char *p = text; p && *p; ) {
			// En modo POSIX, ! es el número de historial y !! un !
			if (*p == '!' && shell.options.posix) {
				if (p[1] == '!') {
					text_append_char(&out, '!');
					p += 2;
				} else {
					append_number(&out, (long)history_histcmd());
					p++;
				}
				continue;
			}
			if (*p != '\\' || !p[1]) {
				text_append_char(&out, *p++);
				continue;
			}

			char c = p[1];
			p += 2;
			switch (c) {
				case 'a':	text_append_char(&out, '\a');				break;
				case 'e':	text_append_char(&out, '\033');				break;
				case 'r':	text_append_char(&out, '\r');				break;
				case 'n':	text_append_char(&out, '\n');				break;
				case '\\':	text_append_char(&out, '\\');				break;
				case 'd':	append_time(&out, "%a %b %d");				break;
				case 't':	append_time(&out, "%H:%M:%S");				break;
				case 'T':	append_time(&out, "%I:%M:%S");				break;
				case '@':	append_time(&out, "%I:%M %p");				break;
				case 'A':	append_time(&out, "%H:%M");					break;
				case 'h':	append_host(&out, 0);						break;
				case 'H':	append_host(&out, 1);						break;
				case 'u':	append_user(&out);							break;
				case 'l':	append_tty(&out);							break;
				case 'w':	append_directory(&out, 0);					break;
				case 'W':	append_directory(&out, 1);					break;
				case 's':	append_value(&out, shell.name);				break;
				case 'v':	append_value(&out, VERSION);				break;
				case 'V':	append_value(&out, VERSION ".0");			break;
				case 'j':	append_number(&out, jobs_alive());			break;
				case '!':	append_number(&out, (long)history_histcmd());	break;
				case '#':	append_number(&out, shell.command_number);	break;
				case '$':	append_value(&out, (geteuid()) ? "$" : "#");	break;
				case '[':	if (editing) text_append_char(&out, '\001');	break;
				case ']':	if (editing) text_append_char(&out, '\002');	break;
				case 'D': {
					// Sin la llave de cierre, el formato llega hasta el final, como en bash
					if (*p != '{') {
						text_append(&out, "\\D", 2);
						break;
					}
					const char *close = strchr(p, '}');
					if (!close) close = p + strlen(p);
					char format[256];
					size_t len = (size_t)(close - p - 1);
					if (len >= sizeof(format)) len = sizeof(format) - 1;
					memcpy(format, p + 1, len);
					format[len] = '\0';
					append_time(&out, (len) ? format : "%X");
					p = (*close) ? close + 1 : close;
					break;
				}
				case '0': case '1': case '2': case '3': case '4': case '5': case '6': case '7': {
					int value = octal_value(p - 1);
					if (value < 0) {
						text_append_char(&out, '\\');
						p--;
						break;
					}
					if (value) text_append_char(&out, (char)value);
					p += 2;
					break;
				}
				default:
					text_append_char(&out, '\\');
					text_append_char(&out, c);
					break;
			}
		}

		if (!out.value) return (ft_strdup(""));
		return (text_take(&out));
	}

#pragma endregion

#pragma region "Expand"

	static int	g_prompt_depth;		// expansiones de prompt abiertas, unas dentro de otras
	static int	g_prompt_overflow;	// la guarda de pila ha saltado en una de ellas

	// Un texto como prompt: decodificado y, con promptvars, expandido. Las sustituciones y los
	// errores no cambian $? ni descartan la orden siguiente, y ${x?} no termina el shell. Si la
	// expansión falla, queda el texto decodificado sin expandir, como expand_prompt_string de
	// bash. También es ${x@P}
	// Un valor que se contiene a sí mismo (x='${x@P} ${x@P}') recursa hasta la guarda de pila,
	// que corta solo el nivel más hondo: con dos ramas por nivel serían 2^N expansiones (bash
	// muere con SIGSEGV). Si salta la guarda, los niveles abiertos dejan de expandir
	char *prompt_string(const char *value, int editing) {
		char *decoded = prompt_decode(value, editing);
		if (!decoded || !shell.options.promptvars || g_prompt_overflow) return (decoded);

		// Una sustitución del prompt crea hijos: el texto va a la pila de limpieza mientras tanto
		int			exit_code = shell.exit_code;
		int			exiting = shell.exit;
		unsigned	trips = executor_stack_trips();
		t_cleanup	cleanup;
		cleanup_push(&cleanup, free, decoded);
		g_prompt_depth++;
		char *expanded = expand_text(decoded, strlen(decoded), SEGMENT_DOUBLE, 0);
		g_prompt_depth--;
		cleanup_pop(&cleanup);
		if (executor_stack_trips() != trips) g_prompt_overflow = 1;
		if (!g_prompt_depth) g_prompt_overflow = 0;
		shell.exit_code = exit_code;
		shell.exit = exiting;
		shell.discard = DISCARD_NONE;
		if (!expanded) return (decoded);
		free(decoded);
		return (expanded);
	}

	// El prompt de la variable name. NULL si no existe
	char *prompt_expand(const char *name, int editing) {
		const char *value = variable_scalar_get(shell.env, name);
		if (!value) return (NULL);
		return (prompt_string(value, editing));
	}

#pragma endregion

#pragma region "Update"

	// Recalcula PS1 o PS2 para el editor. Sin la variable, el prompt queda vacío
	void prompt_update(int type) {
		const char	*name = (type == PS1) ? "PS1" : "PS2";
		char		*prompt = prompt_expand(name, 1);

		if (!prompt) prompt = ft_strdup("");
		if (type == PS1) {
			free(prompt_PS1);
			prompt_PS1 = prompt;
		} else {
			free(prompt_PS2);
			prompt_PS2 = prompt;
		}
	}

	void prompt_clear(int type) {
		if ((type == PS1 || type == BOTH) && prompt_PS1) { free(prompt_PS1); prompt_PS1 = NULL; }
		if ((type == PS2 || type == BOTH) && prompt_PS2) { free(prompt_PS2); prompt_PS2 = NULL; }
	}

#pragma endregion

#pragma region "Initialize"

	// En un shell interactivo, PS1 (el prompt de 42sh), PS2 y MAILCHECK, si no vienen del
	// entorno, como bash. El historial solo lo usa el modo interactivo, y sus variables también
	int prompt_initialize() {
		// \# cuenta desde 1 las órdenes leídas en modo interactivo; fuera de él, como bash, es 0
		shell.command_number = (shell.mode == MD_INTERACTIVE);
		if (shell.interactive) {
			if (!variable_get(shell.env, "PS1", 1)) variable_scalar_set(shell.env, "PS1", PS1_DEFAULT, 0, VAR_NONE, 0);
			if (!variable_get(shell.env, "PS2", 1)) variable_scalar_set(shell.env, "PS2", "> ", 0, VAR_NONE, 0);

			// MAILCHECK cada 60 segundos (600 en modo POSIX), entera aunque venga del entorno
			if (!variable_get(shell.env, "MAILCHECK", 1)) variable_scalar_set(shell.env, "MAILCHECK", (shell.options.posix) ? "600" : "60", 0, VAR_NONE, 0);
			t_var *mailcheck = variable_get(shell.env, "MAILCHECK", 1);
			if (mailcheck) mailcheck->flags |= VAR_INTEGER;
			shell.error = 0;
		}
		if (shell.mode == MD_INTERACTIVE) {
			// El historial, como bash: HISTFILE, y 500 órdenes en memoria y en el fichero
			if (!variable_get(shell.env, "HISTFILE", 1)) {
				char *home = get_home();
				if (home && *home && home[strlen(home) - 1] == '/') home[strlen(home) - 1] = '\0';
				if (home) home = ft_strjoin(home, "/.42sh_history", J_FREE_VAL_1);
				if (home) variable_scalar_set(shell.env, "HISTFILE", home, 0, VAR_NONE, 0);
				free(home);
			}
			if (!variable_get(shell.env, "HISTSIZE", 1)) variable_scalar_set(shell.env, "HISTSIZE", "500", 0, VAR_NONE, 0);
			if (!variable_get(shell.env, "HISTFILESIZE", 1)) variable_scalar_set(shell.env, "HISTFILESIZE", "500", 0, VAR_NONE, 0);
			shell.error = 0;
		}

		prompt_update(PS1);
		prompt_update(PS2);
		return (0);
	}

#pragma endregion
