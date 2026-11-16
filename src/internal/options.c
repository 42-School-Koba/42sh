#pragma region "Includes"

	#include "terminal/colors.h"
	#include "internal/shell.h"
	#include "parser/lexer.h"
	#include "executor/function.h"
	#include "utils/utils.h"

#pragma endregion

#pragma region "Variables"

	typedef struct s_option {
		const char	*name;          // Long option name
		int			*value;         // Pointer to option value
		int			type;           // O_SET, O_SHOPT
		char		short_opt;      // Short option (0 if none)
	} t_option;

	// En el orden en que bash los lista: primero los de set y después los de shopt. Al final
	// de los de set, los propios del editor de 42sh
	static t_option options[] = {
		//	=== SET ===
		{	"allexport",				&shell.options.allexport,					O_SET,		'a'	},
		{	"braceexpand",				&shell.options.braceexpand,					O_SET,		'B'	},
		{	"emacs",					&shell.options.emacs,						O_SET,		0	},
		{	"errexit",					&shell.options.errexit,						O_SET,		'e'	},
		{	"errtrace",					&shell.options.errtrace,					O_SET,		'E'	},
		{	"functrace",				&shell.options.functrace,					O_SET,		'T'	},
		{	"hashall",					&shell.options.hashall,						O_SET,		'h'	},
		{	"histexpand",				&shell.options.histexpand,					O_SET,		'H'	},
		{	"history",					&shell.options.history,						O_SET,		0	},
		{	"ignoreeof",				&shell.options.ignoreeof,					O_SET,		0	},
		{	"interactive-comments",		&shell.options.interactive_comments,		O_SET,		0	},
		{	"keyword",					&shell.options.keyword,						O_SET,		'k'	},
		{	"monitor",					&shell.options.monitor,						O_SET,		'm'	},
		{	"noclobber",				&shell.options.noclobber,					O_SET,		'C'	},
		{	"noexec",					&shell.options.noexec,						O_SET,		'n'	},
		{	"noglob",					&shell.options.noglob,						O_SET,		'f'	},
		{	"nolog",					&shell.options.nolog,						O_SET,		0	},
		{	"notify",					&shell.options.notify,						O_SET,		'b'	},
		{	"nounset",					&shell.options.nounset,						O_SET,		'u'	},
		{	"onecmd",					&shell.options.onecmd,						O_SET,		't'	},
		{	"physical",					&shell.options.physical,					O_SET,		'P'	},
		{	"pipefail",					&shell.options.pipefail,					O_SET,		0	},
		{	"posix",					&shell.options.posix,						O_SET,		0	},
		{	"privileged",				&shell.options.privileged,					O_SET,		'p'	},
		{	"verbose",					&shell.options.verbose,						O_SET,		'v'	},
		{	"vi",						&shell.options.vi,							O_SET,		0	},
		{	"xtrace",					&shell.options.xtrace,						O_SET,		'x'	},
		{	"hide_ctrl_chars",			&shell.options.hide_ctrl_chars,				O_SET,		0	},
		{	"multiwidth_chars",			&shell.options.multiwidth_chars,			O_SET,		0	},
		{	"system_clipboard",			&shell.options.system_clipboard,			O_SET,		0	},

		//	=== SHOPT ===
		{	"autocd",					&shell.options.autocd,						O_SHOPT,	0	},
		{	"assoc_expand_once",		&shell.options.assoc_expand_once,			O_SHOPT,	0	},
		{	"cdable_vars",				&shell.options.cdable_vars,					O_SHOPT,	0	},
		{	"cdspell",					&shell.options.cdspell,						O_SHOPT,	0	},
		{	"checkhash",				&shell.options.checkhash,					O_SHOPT,	0	},
		{	"checkjobs",				&shell.options.checkjobs,					O_SHOPT,	0	},
		{	"checkwinsize",				&shell.options.checkwinsize,				O_SHOPT,	0	},
		{	"cmdhist",					&shell.options.cmdhist,						O_SHOPT,	0	},
		{	"compat31",					&shell.options.compat31,					O_SHOPT,	0	},
		{	"compat32",					&shell.options.compat32,					O_SHOPT,	0	},
		{	"compat40",					&shell.options.compat40,					O_SHOPT,	0	},
		{	"compat41",					&shell.options.compat41,					O_SHOPT,	0	},
		{	"compat42",					&shell.options.compat42,					O_SHOPT,	0	},
		{	"compat43",					&shell.options.compat43,					O_SHOPT,	0	},
		{	"compat44",					&shell.options.compat44,					O_SHOPT,	0	},
		{	"complete_fullquote",		&shell.options.complete_fullquote,			O_SHOPT,	0	},
		{	"direxpand",				&shell.options.direxpand,					O_SHOPT,	0	},
		{	"dirspell",					&shell.options.dirspell,					O_SHOPT,	0	},
		{	"dotglob",					&shell.options.dotglob,						O_SHOPT,	0	},
		{	"execfail",					&shell.options.execfail,					O_SHOPT,	0	},
		{	"expand_aliases",			&shell.options.expand_aliases,				O_SHOPT,	0	},
		{	"extdebug",					&shell.options.extdebug,					O_SHOPT,	0	},
		{	"extglob",					&shell.options.extglob,						O_SHOPT,	0	},
		{	"extquote",					&shell.options.extquote,					O_SHOPT,	0	},
		{	"failglob",					&shell.options.failglob,					O_SHOPT,	0	},
		{	"force_fignore",			&shell.options.force_fignore,				O_SHOPT,	0	},
		{	"globasciiranges",			&shell.options.globasciiranges,				O_SHOPT,	0	},
		{	"globskipdots",				&shell.options.globskipdots,				O_SHOPT,	0	},
		{	"globstar",					&shell.options.globstar,					O_SHOPT,	0	},
		{	"gnu_errfmt",				&shell.options.gnu_errfmt,					O_SHOPT,	0	},
		{	"histappend",				&shell.options.histappend,					O_SHOPT,	0	},
		{	"histreedit",				&shell.options.histreedit,					O_SHOPT,	0	},
		{	"histverify",				&shell.options.histverify,					O_SHOPT,	0	},
		{	"hostcomplete",				&shell.options.hostcomplete,				O_SHOPT,	0	},
		{	"huponexit",				&shell.options.huponexit,					O_SHOPT,	0	},
		{	"inherit_errexit",			&shell.options.inherit_errexit,				O_SHOPT,	0	},
		{	"interactive_comments",		&shell.options.interactive_comments,		O_SHOPT,	0	},
		{	"lastpipe",					&shell.options.lastpipe,					O_SHOPT,	0	},
		{	"lithist",					&shell.options.lithist,						O_SHOPT,	0	},
		{	"localvar_inherit",			&shell.options.localvar_inherit,			O_SHOPT,	0	},
		{	"localvar_unset",			&shell.options.localvar_unset,				O_SHOPT,	0	},
		{	"login_shell",				&shell.options.login_shell,					O_SHOPT,	0	},
		{	"mailwarn",					&shell.options.mailwarn,					O_SHOPT,	0	},
		{	"no_empty_cmd_completion",	&shell.options.no_empty_cmd_completion,		O_SHOPT,	0	},
		{	"nocaseglob",				&shell.options.nocaseglob,					O_SHOPT,	0	},
		{	"nocasematch",				&shell.options.nocasematch,					O_SHOPT,	0	},
		{	"noexpand_translation",		&shell.options.noexpand_translation,		O_SHOPT,	0	},
		{	"nullglob",					&shell.options.nullglob,					O_SHOPT,	0	},
		{	"patsub_replacement",		&shell.options.patsub_replacement,			O_SHOPT,	0	},
		{	"progcomp",					&shell.options.progcomp,					O_SHOPT,	0	},
		{	"progcomp_alias",			&shell.options.progcomp_alias,				O_SHOPT,	0	},
		{	"promptvars",				&shell.options.promptvars,					O_SHOPT,	0	},
		{	"restricted_shell",			&shell.options.restricted_shell,			O_SHOPT,	0	},
		{	"shift_verbose",			&shell.options.shift_verbose,				O_SHOPT,	0	},
		{	"sourcepath",				&shell.options.sourcepath,					O_SHOPT,	0	},
		{	"varredir_close",			&shell.options.varredir_close,				O_SHOPT,	0	},
		{	"xpg_echo",					&shell.options.xpg_echo,					O_SHOPT,	0	},

		{	NULL,						NULL,										0,			0	}
	};

#pragma endregion

#pragma region "Name"

	// Nombre de la opción index de la tabla, y su tipo. NULL pasado el final. Lo usa el autocompletado
	const char *option_name(size_t index, int *type) {
		if (index >= sizeof(options) / sizeof(options[0]) - 1) return (NULL);
		*type = options[index].type;
		return (options[index].name);
	}

#pragma endregion

#pragma region "Set"

	// Sin @, la quita de COMP_WORDBREAKS; con ella, la pone delante si no está. Si no existe, nada
	static void hostcomplete_wordbreaks(int value) {
		const char *breaks = variable_scalar_get(shell.env, "COMP_WORDBREAKS");
		shell.error = 0;
		if (!breaks || (value && strchr(breaks, '@'))) return;

		t_text updated = {0};
		if (value) text_append_char(&updated, '@');
		for (const char *c = breaks; *c; ++c)
			if (value || *c != '@') text_append_char(&updated, *c);
		char *text = text_take(&updated);
		if (text) variable_scalar_set(shell.env, "COMP_WORDBREAKS", text, 0, VAR_NONE, 0);
		shell.error = 0;
		free(text);
	}

	int option_set(const char *name, int value, int type) {
		if (!name) return (0);

		for (int i = 0; options[i].name; ++i) {
			if (!strcmp(options[i].name, name)) {
				int match = 0;
				if (type == O_SHOPT)	match = (options[i].type == O_SHOPT);
				if (type == O_SET)		match = (options[i].type == O_SET);
				if (!match) return (shell.error = E_SOPT_INVALID, 1);

				// Activar emacs o vi desactiva el otro; desactivarlos no activa nada, como en bash
				if (value && !strcmp(options[i].name, "emacs")) shell.options.vi = 0;
				if (value && !strcmp(options[i].name, "vi")) shell.options.emacs = 0;

				// hostcomplete pone o quita la @ de COMP_WORDBREAKS, como enable_hostname_completion
				if (!strcmp(options[i].name, "hostcomplete")) hostcomplete_wordbreaks(value);

				// extdebug activa o desactiva también set -E y set -T, y la primera vez llena
				// BASH_ARGV y BASH_ARGC con los parámetros posicionales, como en bash
				if (!strcmp(options[i].name, "extdebug")) {
					shell.options.errtrace = shell.options.functrace = (value != 0);
					if (value) function_args_init();
				}

				// restricted_shell no se cambia: shopt la deja como estaba la primera vez que se
				// usa, según el modo restringido y el nombre, como set_restricted_shell de bash
				if (!strcmp(options[i].name, "restricted_shell")) {
					static int saved = -1;
					if (saved == -1) saved = (shell.restricted || shell_restricted_name());
					*options[i].value = saved;
					return (0);
				}

				// set +p pasa al usuario y al grupo reales, como disable_priv_mode
				if (!value && !strcmp(options[i].name, "privileged")) shell_drop_privileges(0);

				*options[i].value = value;
				return (0);
			}
		}

		return (shell.error = E_SOPT_INVALID, 1);
	}

	int option_set_char(char c, int value) {
		for (int i = 0; options[i].name; ++i) {
			if (options[i].short_opt == c) {
				if (!value && c == 'p') shell_drop_privileges(0);
				*options[i].value = value;
				return (0);
			}
		}

		return (shell.error = E_SOPT_INVALID, 1);
	}

#pragma endregion

#pragma region "Value"

	// 1 o 0 según esté activada, o -1 si no hay una opción de ese tipo con ese nombre
	int option_value(const char *name, int type) {
		for (int i = 0; name && options[i].name; ++i) {
			if (options[i].type == type && !strcmp(options[i].name, name)) return (*options[i].value != 0);
		}
		return (-1);
	}

#pragma endregion

#pragma region "Letters"

	// Letras de las opciones de set, en el orden de la tabla, para el uso de 42sh --help
	void options_letters(char *out, size_t size) {
		size_t len = 0;

		if (!size) return;
		for (int i = 0; options[i].name && len + 1 < size; ++i) {
			if (options[i].type == O_SET && options[i].short_opt) out[len++] = options[i].short_opt;
		}
		out[len] = '\0';
	}

#pragma endregion

#pragma region "Names"

	// Las opciones activadas de un tipo, separadas por «:», como SHELLOPTS (O_SET) y BASHOPTS
	// (O_SHOPT). Con out NULL devuelve lo que ocuparían todas, con el nulo final. Las del editor
	// de 42sh no salen: un bash que herede SHELLOPTS las rechazaría
	size_t options_names(int type, char *out, size_t size) {
		size_t len = 0;

		for (int i = 0; options[i].name; ++i) {
			if (options[i].type != type || (out && !*options[i].value)) continue;
			if (!strcmp(options[i].name, "hide_ctrl_chars") || !strcmp(options[i].name, "multiwidth_chars") || !strcmp(options[i].name, "system_clipboard")) continue;
			size_t name_len = strlen(options[i].name);
			if (out && len + (len != 0) + name_len + 1 > size) break;
			if (out && len) out[len] = ':';
			if (len) len++;
			if (out) memcpy(out + len, options[i].name, name_len);
			len += name_len;
		}

		if (out && size) out[(len < size) ? len : size - 1] = '\0';
		return (len + 1);
	}

	// Activa las opciones de una lista como la de SHELLOPTS o BASHOPTS. Como bash, avisa de las de
	// SHELLOPTS que no existen y calla las de BASHOPTS
	void options_from_names(int type, const char *names) {
		char *copy = ft_strdup(names);
		if (!copy) return;

		char *saveptr = NULL;
		for (char *name = strtok_r(copy, ":", &saveptr); name; name = strtok_r(NULL, ":", &saveptr))
			if (option_set(name, 1, type) && type == O_SET) error_print("%s: invalid option name", name);
		free(copy);
	}

#pragma endregion

#pragma region "Get"

	int option_get(const char *name) {
		for (int i = 0; options[i].name; ++i) {
			if (!strcmp(options[i].name, name)) {
				return (*options[i].value);
			}
		}
		return (-1);
	}

	int option_get_char(char c) {
		for (int i = 0; options[i].name; ++i) {
			if (options[i].short_opt == c) {
				return (*options[i].value);
			}
		}
		return (-1);
	}

#pragma endregion

#pragma region "Print"

	// Una opción, como la escribe bash: "nombre<relleno>\ton" o, con reusable, la orden que
	// la deja igual (set -o, set +o, shopt -s o shopt -u). En un terminal, con colores
	static void option_append(t_text *out, const t_option *option, int reusable, int colors) {
		int		on = (*option->value != 0);
		char	line[256];

		if (reusable && option->type == O_SET)	snprintf(line, sizeof(line), "set %co %s\n", on ? '-' : '+', option->name);
		else if (reusable)						snprintf(line, sizeof(line), "shopt %s %s\n", on ? "-s" : "-u", option->name);
		else if (colors)						snprintf(line, sizeof(line), "%s%-24s%s%s\n" NC, CYAN300, option->name, on ? GREEN500 : RED500, on ? "on" : "off");
		else									snprintf(line, sizeof(line), "%-15s\t%s\n", option->name, on ? "on" : "off");
		text_append(out, line, strlen(line));
	}

	// Escribe lo acumulado. Devuelve 1 si falla, con errno
	static int options_write(t_text *out) {
		int failed = 0;

		if (out->len && write_all(STDOUT_FILENO, out->value, out->len)) failed = 1;
		text_free(out);
		return (failed);
	}

	// Una opción por su nombre. Devuelve 1 si no existe, con shell.error a E_SOPT_INVALID, o si
	// falla al escribir, con errno
	int option_print(const char *name, int type, int reusable, int suppress) {
		for (int i = 0; options[i].name; ++i) {
			if (options[i].type != type || strcmp(options[i].name, name)) continue;
			if (suppress) return (0);

			shell.error = 0;
			t_text out = {0};
			option_append(&out, &options[i], reusable, !reusable && isatty(STDOUT_FILENO));
			return (options_write(&out));
		}
		return (shell.error = E_SOPT_INVALID, 1);
	}

	// Todas las de un tipo, en el orden de bash. filter es -1 para todas, 1 para las activadas
	// y 0 para las desactivadas
	int options_print(int type, int reusable, int suppress, int filter) {
		t_text	out = {0};
		int		colors = (!reusable && isatty(STDOUT_FILENO));

		if (suppress) return (0);
		for (int i = 0; options[i].name; ++i) {
			if (options[i].type != type) continue;
			if (filter >= 0 && (*options[i].value != 0) != filter) continue;
			option_append(&out, &options[i], reusable, colors);
		}
		return (options_write(&out));
	}

#pragma endregion

#pragma region "Initialize"

	void options_initialize() {
		//	=== SHELL ===
		shell.options.allexport					= 0;
		shell.options.errexit					= 0;
		shell.options.errtrace					= 0;
		shell.options.functrace					= 0;
		shell.options.nounset					= 0;
		shell.options.noclobber					= 0;
		shell.options.noexec					= 0;
		shell.options.notify					= 0;
		shell.options.monitor					= 0;
		shell.options.privileged				= 0;
		shell.options.pipefail					= 0;
		shell.options.hashall					= 1;
		shell.options.ignoreeof					= 0;
		shell.options.execfail					= 0;
		shell.options.checkjobs					= 0;
		shell.options.huponexit					= 0;
		shell.options.inherit_errexit			= 0;
		shell.options.login_shell				= 0;
		shell.options.restricted_shell			= 0;

		//	=== READINPUT ===
		shell.options.emacs						= 0;
		shell.options.vi						= 0;
		shell.options.hide_ctrl_chars			= 0;
		shell.options.multiwidth_chars			= 1;
		shell.options.system_clipboard			= 0;

		//	=== HISTORY ===
		shell.options.history					= 0;
		shell.options.histexpand				= 0;
		shell.options.histappend				= 0;
		shell.options.lithist					= 0;
		shell.options.histreedit				= 0;
		shell.options.histverify				= 0;

		//	=== EXPANSION ===
		shell.options.expand_aliases			= 0;
		shell.options.braceexpand				= 1;
		shell.options.noglob					= 0;
		shell.options.dotglob					= 0;
		shell.options.nullglob					= 0;
		shell.options.failglob					= 0;
		shell.options.nocaseglob				= 0;
		shell.options.nocasematch				= 0;
		shell.options.extglob					= 0;
		shell.options.globstar					= 0;
		shell.options.globasciiranges			= 1;
		shell.options.globskipdots				= 1;
		shell.options.extquote					= 1;
		shell.options.patsub_replacement		= 1;

		//	=== DIRECTORY ===
		shell.options.physical					= 0;
		shell.options.cdable_vars				= 0;
		shell.options.autocd					= 0;
		shell.options.cdspell					= 0;
		shell.options.dirspell					= 0;
		shell.options.direxpand					= 0;
		shell.options.checkwinsize				= 1;

		//	=== COMPLETION ===
		shell.options.progcomp					= 1;
		shell.options.progcomp_alias			= 0;
		shell.options.hostcomplete				= 1;
		shell.options.no_empty_cmd_completion	= 0;
		shell.options.complete_fullquote		= 1;
		shell.options.force_fignore				= 1;

		//	=== EXECUTION ===
		shell.options.checkhash					= 0;
		shell.options.sourcepath				= 1;
		shell.options.lastpipe					= 0;

		//	=== VARIABLE ===
		shell.options.assoc_expand_once			= 0;
		shell.options.localvar_inherit			= 0;
		shell.options.localvar_unset			= 0;

		//	=== PROMPT ===
		shell.options.promptvars				= 1;

		//	=== DEBUG ===
		shell.options.verbose					= 0;
		shell.options.xtrace					= 0;
		shell.options.extdebug					= 0;
		shell.options.shift_verbose				= 0;
		shell.options.gnu_errfmt				= 0;
		shell.options.xpg_echo					= 0;
		shell.options.interactive_comments		= 1;
		shell.options.posix						= 0;

		//	=== SOLO COMPATIBILIDAD ===
		shell.options.keyword					= 0;
		shell.options.nolog						= 0;
		shell.options.onecmd					= 0;
		shell.options.cmdhist					= 1;
		shell.options.compat31					= 0;
		shell.options.compat32					= 0;
		shell.options.compat40					= 0;
		shell.options.compat41					= 0;
		shell.options.compat42					= 0;
		shell.options.compat43					= 0;
		shell.options.compat44					= 0;
		shell.options.mailwarn					= 0;
		shell.options.noexpand_translation		= 0;
		shell.options.varredir_close			= 0;
	}

#pragma endregion
