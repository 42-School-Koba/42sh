#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <errno.h>
	#include <stdio.h>
	#include <string.h>

#pragma endregion

#pragma region "Index"

	static unsigned int hash_index(const char *key) {
		unsigned int hash = 0;

		while (*key) hash = (hash * 31) + *key++;
		return (hash % HASH_SIZE);
	}

#pragma endregion

#pragma region "Import"

	#pragma region "Builtin"

		static int builtin_add(const char *name, int disabled, int special, int (*execute)(int argc, char **argv), int (*help)(int format, int no_print)) {
			if (!name) return (0);

			t_builtin *new_builtin = builtin_find(name);
			if (new_builtin) {
				if (disabled != -1)	new_builtin->disabled = disabled;
				if (special  != -1)	new_builtin->special  = special;
				if (execute)		new_builtin->execute  = execute;
				if (help)			new_builtin->help     = help;

				return (0);
			}

			unsigned int index = hash_index(name);
			new_builtin = calloc(1, sizeof(t_builtin));
			new_builtin->name = ft_strdup(name);

			if (disabled != -1)	new_builtin->disabled = disabled;
			if (special  != -1)	new_builtin->special  = special;
			if (execute)		new_builtin->execute  = execute;
			if (help)			new_builtin->help     = help;
			new_builtin->next = shell.builtin[index];
			shell.builtin[index] = new_builtin;

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Export"

	#pragma region "Write Check"

		// Antes de cada builtin: los fallos de escritura anteriores no cuentan
		void builtin_write_reset(void) {
			clearerr(stdout);
			print_take_failure();
		}

		// Como sh_chkwrite de bash: vacía stdout y, si algo no se pudo escribir (con print o con
		// printf), avisa con «nombre: write error» y devuelve 1. Si no, devuelve status
		int builtin_write_check(const char *name, int status) {
			int error = 0;

			if (fflush(stdout) == EOF || ferror(stdout)) error = (errno) ? errno : EIO;
			int failure = print_take_failure();
			if (!error) error = failure;
			if (!error) return (status);

			clearerr(stdout);
			error_print("%s: write error: %s", name, strerror(error));
			return (1);
		}

	#pragma endregion

	#pragma region "Builtin"

		t_builtin *builtin_find(const char *name) {
			if (!name) return (NULL);

			unsigned int index = hash_index(name);
			t_builtin *builtin = shell.builtin[index];

			while (builtin) {
				if (!strcmp(builtin->name, name)) return (builtin);
				builtin = builtin->next;
			}

			return (NULL);
		}

		int builtin_isactive(const char *name) {
			if (!name) return (0);

			t_builtin *builtin = shell.builtin[hash_index(name)];
			while (builtin) {
				if (!strcmp(builtin->name, name)) return (!builtin->disabled);
				builtin = builtin->next;
			}

			return (0);
		}

	#pragma endregion

	#pragma region "Array"

		char **builtin_to_array(int disabled, int special, int sort) {
			size_t i = 0;

			for (unsigned int index = 0; index < HASH_SIZE; index++) {
				t_builtin *builtin = shell.builtin[index];
				while (builtin) {
					if (builtin->name && (builtin->disabled == disabled || disabled == 2) && (!special || builtin->special == special)) i++;
					builtin = builtin->next;
				}
			}

			if (i == 0) return (NULL);
			char **array = malloc((i + 1) * sizeof(char *));

			i = 0;
			for (unsigned int index = 0; index < HASH_SIZE; index++) {
				t_builtin *builtin = shell.builtin[index];
				while (builtin) {
					if (builtin->name && (builtin->disabled == disabled || disabled == 2) && (!special || builtin->special == special)) {
						array[i] = ft_strdup(builtin->name);
						i++;
					}
					builtin = builtin->next;
				}
			} array[i] = NULL;

			if (sort) array_sort(array, sort);
			return (array);
		}

	#pragma endregion

	#pragma region "Help Text"

		// Cada línea del texto con la sangría de bash (BASE_INDENT), también las vacías
		static void help_lines(const char *text) {
			while (text && *text) {
				const char	*end = strchr(text, '\n');
				size_t		len = strlen(text);
				if (end) len = (size_t)(end - text);

				char *line = ft_strndup(text, len);
				print(STDOUT_FILENO, "    ", P_JOIN);
				print(STDOUT_FILENO, line, P_FREE_JOIN);
				print(STDOUT_FILENO, "\n", P_JOIN);
				text += len;
				if (*text == '\n') text++;
			}
		}

		// La ayuda de un builtin o de un tema de help, como help_builtin de bash: help -s escribe
		// la sintaxis, help -d la descripción, help el texto entero y help -m una página de
		// manual. msg es el texto sin la descripción ni la sangría, con una línea por \n. Con
		// no_print se queda en el búfer de print, para que help junte varias
		int builtin_help(int format, int no_print, const char *name, const char *syntax, const char *description, const char *msg) {
			if (!no_print) print(STDOUT_FILENO, NULL, P_RESET);

			if (format == HELP_SYNTAX || format == HELP_NORMAL) {
				print(STDOUT_FILENO, name, P_JOIN);
				print(STDOUT_FILENO, ": ", P_JOIN);
				print(STDOUT_FILENO, syntax, P_JOIN);
				print(STDOUT_FILENO, "\n", P_JOIN);
			}
			if (format == HELP_DESCRIPTION) {
				print(STDOUT_FILENO, name, P_JOIN);
				print(STDOUT_FILENO, " - ", P_JOIN);
				print(STDOUT_FILENO, description, P_JOIN);
				print(STDOUT_FILENO, "\n", P_JOIN);
			}
			if (format == HELP_NORMAL) {
				help_lines(description);
				help_lines(msg);
			}
			if (format == HELP_MANPAGE) {
				print(STDOUT_FILENO, "NAME\n    ", P_JOIN);
				print(STDOUT_FILENO, name, P_JOIN);
				print(STDOUT_FILENO, " - ", P_JOIN);
				print(STDOUT_FILENO, description, P_JOIN);
				print(STDOUT_FILENO, "\n\nSYNOPSIS\n    ", P_JOIN);
				print(STDOUT_FILENO, syntax, P_JOIN);
				print(STDOUT_FILENO, "\n\nDESCRIPTION\n", P_JOIN);
				help_lines(description);
				help_lines(msg);
				print(STDOUT_FILENO,
					"\n"
					"SEE ALSO\n"
					"    " PROYECTNAME "(1)\n"
					"\n"
					"IMPLEMENTATION\n"
					"    " PROYECTNAME ", version " VERSION "\n"
					"    Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
					"    This is free software: you are free to change and redistribute it.\n"
					"\n", P_JOIN);
			}

			if (!no_print) print(STDOUT_FILENO, NULL, P_PRINT);
			return (0);
		}

	#pragma endregion

	#pragma region "Print"

		// Como list_some_builtins de bash, en orden alfabético: los habilitados como enable NOMBRE y
		// los deshabilitados como enable -n NOMBRE, que se pueden volver a ejecutar. special: solo
		// los especiales
		static int builtin_listed(const t_builtin *builtin, int enabled, int disabled, int special) {
			if (!builtin->name) return (0);
			if (special && !builtin->special) return (0);
			if (builtin->disabled) return (disabled);
			return (enabled);
		}

		void builtin_print(int enabled, int disabled, int special) {
			size_t count = 0;

			for (unsigned int index = 0; index < HASH_SIZE; index++)
				for (t_builtin *builtin = shell.builtin[index]; builtin; builtin = builtin->next)
					count += builtin_listed(builtin, enabled, disabled, special);
			if (!count) return;

			char	**names = malloc((count + 1) * sizeof(char *));
			size_t	i = 0;
			for (unsigned int index = 0; index < HASH_SIZE; index++)
				for (t_builtin *builtin = shell.builtin[index]; builtin; builtin = builtin->next)
					if (builtin_listed(builtin, enabled, disabled, special)) names[i++] = builtin->name;
			names[i] = NULL;
			array_nsort(names, SORT_NORMAL, 0);

			print(STDOUT_FILENO, NULL, P_RESET);
			for (i = 0; names[i]; ++i) {
				if (builtin_find(names[i])->disabled)	print(STDOUT_FILENO, "enable -n ", P_JOIN);
				else									print(STDOUT_FILENO, "enable ", P_JOIN);
				print(STDOUT_FILENO, names[i], P_JOIN);
				print(STDOUT_FILENO, "\n", P_JOIN);
			}
			print(STDOUT_FILENO, NULL, P_PRINT);
			free(names);
		}

	#pragma endregion

	#pragma region "Length"

		size_t builtin_length(int disabled, int special) {
			size_t i = 0;

			for (unsigned int index = 0; index < HASH_SIZE; index++) {
				t_builtin *builtin = shell.builtin[index];
				while (builtin) {
					if (builtin->name && (builtin->disabled == disabled || disabled == 2) && (!special || (!special || builtin->special == special))) i++;
					builtin = builtin->next;
				}
			}

			return (i);
		}

	#pragma endregion

#pragma endregion

#pragma region "Delete"

	#pragma region "Builtin"

		int builtin_delete(const char *name) {
			if (!name) return (1);

			unsigned int index = hash_index(name);
			t_builtin *builtin = shell.builtin[index];
			t_builtin *prev = NULL;

			while (builtin) {
				if (!strcmp(builtin->name, name)) {
					if (prev)	prev->next = builtin->next;
					else		shell.builtin[index] = builtin->next;
					free(builtin->name); free(builtin);
					return (0);
				}
				prev = builtin;
				builtin = builtin->next;
			}
			
			return (1);
		}

	#pragma endregion

	#pragma region "Clear"

		void builtin_clear() {
			for (unsigned int index = 0; index < HASH_SIZE; index++) {
				if (shell.builtin[index]) {
					t_builtin *builtin = shell.builtin[index];
					while (builtin) {
						t_builtin *next = builtin->next;
						free(builtin->name);
						free(builtin);
						builtin = next;
					}
					shell.builtin[index] = NULL;
				}
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "Initialize"

	// When Bash is executing in POSIX mode, the special builtins differ from other builtin commands in three respects:
	//
	// Special builtins are found before shell functions during command lookup.
	// If a special builtin returns an error status, a non-interactive shell exits.
	// Assignment statements preceding the command stay in effect in the shell environment after the command completes.
	// When Bash is not executing in POSIX mode, these builtins behave no differently than the rest of the Bash builtin commands.
	// The Bash POSIX mode is described in Bash POSIX Mode.

	int builtin_initialize() {
		// 42sh
		builtin_add("banner",		0,	0,	&bt_banner,		&bt_banner_help);
		builtin_add("builtin",		0,	0,	&bt_builtin,	&bt_builtin_help);
		builtin_add("compgen",		0,	0,	&bt_compgen,	&bt_compgen_help);
		builtin_add("complete",		0,	0,	&bt_complete,	&bt_complete_help);
		builtin_add("compopt",		0,	0,	&bt_compopt,	&bt_compopt_help);
		builtin_add("declare",		0,	0,	&bt_declare,	&bt_declare_help);
		builtin_add("typeset",		0,	0,	&bt_declare,	&bt_typeset_help);
		builtin_add("dirs",			0,	0,	&bt_dirs,		&bt_dirs_help);
		builtin_add("disown",		0,	0,	&bt_disown,		&bt_disown_help);
		builtin_add("enable",		0,	0,	&bt_enable,		&bt_enable_help);
		builtin_add("help",			0,	0,	&bt_help,		&bt_help_help);
		builtin_add("history",		0,	0,	&bt_history,	&bt_history_help);
		builtin_add("let",			0,	0,	&bt_let,		&bt_let_help);
		builtin_add("local",		0,	0,	&bt_local,		&bt_local_help);
		builtin_add("logout",		0,	0,	&bt_logout,		&bt_logout_help);
		builtin_add("mapfile",		0,	0,	&bt_mapfile,	&bt_mapfile_help);
		builtin_add("readarray",	0,	0,	&bt_mapfile,	&bt_readarray_help);
		builtin_add("popd",			0,	0,	&bt_popd,		&bt_popd_help);
		builtin_add("pushd",		0,	0,	&bt_pushd,		&bt_pushd_help);
		builtin_add("shopt",		0,	0,	&bt_shopt,		&bt_shopt_help);
		builtin_add("suspend",		0,	0,	&bt_suspend,	&bt_suspend_help);

		// Regular
		builtin_add("alias",		0,	0,	&bt_alias,		&bt_alias_help);
		builtin_add("bg",			0,	0,	&bt_bg,			&bt_bg_help);
		builtin_add("caller",		0,	0,	&bt_caller,		&bt_caller_help);
		builtin_add("cd",			0,	0,	&bt_cd,			&bt_cd_help);
		builtin_add("command",		0,	0,	&bt_command,	&bt_command_help);
		builtin_add("echo",			0,	0,	&bt_echo,		&bt_echo_help);
		builtin_add("false",		0,	0,	&bt_false,		&bt_false_help);
		builtin_add("fc",			0,	0,	&bt_fc,			&bt_fc_help);
		builtin_add("fg",			0,	0,	&bt_fg,			&bt_fg_help);
		builtin_add("getopts",		0,	0,	&bt_getopts,	&bt_getopts_help);
		builtin_add("hash",			0,	0,	&bt_hash,		&bt_hash_help);
		builtin_add("jobs",			0,	0,	&bt_jobs,		&bt_jobs_help);
		builtin_add("kill",			0,	0,	&bt_kill,		&bt_kill_help);
		builtin_add("printf",		0,	0,	&bt_printf,		&bt_printf_help);
		builtin_add("pwd",			0,	0,	&bt_pwd,		&bt_pwd_help);
		builtin_add("read",			0,	0,	&bt_read,		&bt_read_help);
		builtin_add("test",			0,	0,	&bt_test,		&bt_test_help);
		builtin_add("[",			0,	0,	&bt_test,		&bt_bracket_help);
		builtin_add("true",			0,	0,	&bt_true,		&bt_true_help);
		builtin_add("type",			0,	0,	&bt_type,		&bt_type_help);
		builtin_add("ulimit",		0,	0,	&bt_ulimit,		&bt_ulimit_help);
		builtin_add("umask",		0,	0,	&bt_umask,		&bt_umask_help);
		builtin_add("unalias",		0,	0,	&bt_unalias,	&bt_unalias_help);
		builtin_add("wait",			0,	0,	&bt_wait,		&bt_wait_help);

		// Special
		builtin_add("break",		0,	1,	&bt_break,		&bt_break_help);
		builtin_add("continue",		0,	1,	&bt_continue,	&bt_continue_help);
		builtin_add(".",			0,	1,	&bt_dot,		&bt_dot_help);
		builtin_add("source",		0,	1,	&bt_dot,		&bt_source_help);
		builtin_add(":",			0,	1,	&bt_dots,		&bt_dots_help);
		builtin_add("eval",			0,	1,	&bt_eval,		&bt_eval_help);
		builtin_add("exec",			0,	1,	&bt_exec,		&bt_exec_help);
		builtin_add("exit",			0,	1,	&bt_exit,		&bt_exit_help);
		builtin_add("export",		0,	1,	&bt_export,		&bt_export_help);
		builtin_add("readonly",		0,	1,	&bt_readonly,	&bt_readonly_help);
		builtin_add("return",		0,	1,	&bt_return,		&bt_return_help);
		builtin_add("set",			0,	1,	&bt_set,		&bt_set_help);
		builtin_add("shift",		0,	1,	&bt_shift,		&bt_shift_help);
		builtin_add("times",		0,	1,	&bt_times,		&bt_times_help);
		builtin_add("trap",			0,	1,	&bt_trap,		&bt_trap_help);
		builtin_add("unset",		0,	1,	&bt_unset,		&bt_unset_help);

		return (0);
	}

#pragma endregion

#pragma region "Execute"

	int builtin_exec(int argc, char **argv) {
		if (!argc) return (0);

		t_builtin *builtin = builtin_find(argv[0]);
		if (builtin && !builtin->disabled) {
			int exit_code = builtin->execute(argc, argv);
			if (exit_code != -1) shell.exit_code = exit_code;
			return (1);
		}

		return (0);
	}

#pragma endregion
