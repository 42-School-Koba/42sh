#pragma once

#pragma region "Includes"

	#include <stddef.h>

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		// Formato de describe_command, como los CDESC_* de bash
		enum e_describe {
			DESCRIBE_SHORT			= 1 << 0,	// "ls is /usr/bin/ls"
			DESCRIBE_TYPE			= 1 << 1,	// type -t: "file"
			DESCRIBE_PATH_ONLY		= 1 << 2,	// type -p: solo la ruta de un fichero
			DESCRIBE_FORCE_PATH		= 1 << 3,	// type -P: solo el PATH, sin alias, builtins ni funciones
			DESCRIBE_ALL			= 1 << 4,	// type -a: todas las coincidencias
			DESCRIBE_NO_FUNCS		= 1 << 5,	// type -f: sin funciones
			DESCRIBE_REUSABLE		= 1 << 6,	// command -v: "alias ll='ls'", "cd", "/usr/bin/ls"
			DESCRIBE_ABSPATH		= 1 << 7,	// command -v y -V: rutas relativas desde la raíz
			DESCRIBE_STDPATH		= 1 << 8	// command -p: el PATH estándar del sistema
		};

		// Dónde se resuelve un escape con barra: el formato de printf, un argumento de %b o echo
		typedef enum e_escape_mode {
			ESCAPE_FORMAT,
			ESCAPE_ARGUMENT,
			ESCAPE_ECHO
		} t_escape_mode;

		enum e_builtin_help {
			HELP_SYNTAX,
			HELP_DESCRIPTION,
			HELP_NORMAL,
			HELP_MANPAGE
		};

	#pragma endregion

	#pragma region "Structures"

		typedef struct s_arg t_arg;
		typedef struct s_builtin{
			char				*name;
			int					disabled;
			int					special;
			int					(*execute)(int argc, char **argv);
			int					(*help)(int format, int no_print);
			struct s_builtin	*next;
		} t_builtin;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	typedef struct s_parse_result t_parse_result;

	//	======= BUILTIN_HASH =======
	t_builtin	*builtin_find(const char *name);
	void		builtin_write_reset(void);
	int			builtin_write_check(const char *name, int status);
	int			builtin_isactive(const char *name);
	char		**builtin_to_array(int disabled, int special, int sort);
	void		builtin_print(int enabled, int disabled, int special);
	int			builtin_help(int format, int no_print, const char *name, const char *syntax, const char *description, const char *msg);
	size_t		builtin_length(int disabled, int special);
	void		builtin_clear();
	int			builtin_delete(const char *name);
	int			builtin_initialize();
	int			builtin_exec(int argc, char **argv);
	int			describe_command(const char *name, int flags);

	//	====== BUILTINS (42SH) =====
	int			bt_banner(int argc, char **argv);
	int			bt_banner_help(int format, int no_print);
	int			bt_builtin(int argc, char **argv);
	int			bt_builtin_help(int format, int no_print);
	int			bt_compgen(int argc, char **argv);
	int			bt_compgen_help(int format, int no_print);
	int			bt_complete(int argc, char **argv);
	int			bt_complete_help(int format, int no_print);
	int			bt_compopt(int argc, char **argv);
	int			bt_compopt_help(int format, int no_print);
	int			bt_declare(int argc, char **argv);
	int			declare_names(t_parse_result *result, const char *builtin, int local);
	int			declare_name(const char *arg, int set, int unset, int local, const char *builtin);
	int			declare_print(t_parse_result *result, const char *builtin, int local);
	int			declare_functions(t_parse_result *result, const char *builtin);
	int			declare_attribute(const char *arg, int attribute, int undo, int type, const char *builtin);
	int			declare_is_declaration(const char *name);
	int			attribute_type(t_parse_result *result, const char *arg);
	int			attribute_filter(t_parse_result *result, int attribute);
	int			declare_compound_check(const char *command, const char *text, int typed, int associative, int global);
	int			bt_declare_help(int format, int no_print);
	int			bt_typeset_help(int format, int no_print);
	int			bt_dirs(int argc, char **argv);
	int			bt_dirs_help(int format, int no_print);
	int			bt_disown(int argc, char **argv);
	int			bt_disown_help(int format, int no_print);
	int			bt_enable(int argc, char **argv);
	int			bt_enable_help(int format, int no_print);
	int			bt_help(int argc, char **argv);
	int			bt_help_help(int format, int no_print);
	int			bt_history(int argc, char **argv);
	int			bt_history_help(int format, int no_print);
	int			bt_let(int argc, char **argv);
	int			bt_let_help(int format, int no_print);
	int			bt_local(int argc, char **argv);
	int			bt_local_help(int format, int no_print);
	int			bt_logout(int argc, char **argv);
	int			bt_logout_help(int format, int no_print);
	int			bt_mapfile(int argc, char **argv);
	int			bt_mapfile_help(int format, int no_print);
	int			bt_readarray_help(int format, int no_print);
	int			bt_popd(int argc, char **argv);
	int			bt_popd_help(int format, int no_print);
	int			bt_pushd(int argc, char **argv);
	int			bt_pushd_help(int format, int no_print);
	int			bt_shopt(int argc, char **argv);
	int			bt_shopt_help(int format, int no_print);
	int			bt_suspend(int argc, char **argv);
	int			bt_suspend_help(int format, int no_print);

	//	==== BUILTINS (Regular) ====
	int			bt_alias(int argc, char **argv);
	int			bt_alias_help(int format, int no_print);
	int			bt_bg(int argc, char **argv);
	int			bt_bg_help(int format, int no_print);
	int			bt_cd(int argc, char **argv);
	int			bt_cd_help(int format, int no_print);
	int			bt_command(int argc, char **argv);
	int			bt_command_help(int format, int no_print);
	int			bt_echo(int argc, char **argv);
	int			bt_echo_help(int format, int no_print);
	int			bt_false(int argc, char **argv);
	int			bt_false_help(int format, int no_print);
	int			bt_fc(int argc, char **argv);
	int			bt_fc_help(int format, int no_print);
	int			bt_fg(int argc, char **argv);
	int			bt_fg_help(int format, int no_print);
	int			bt_getopts(int argc, char **argv);
	void		getopts_reset(const char *value);
	void		getopts_opterr(const char *value);
	int			bt_hash(int argc, char **argv);
	int			bt_hash_help(int format, int no_print);
	int			bt_jobs(int argc, char **argv);
	int			bt_jobs_help(int format, int no_print);
	int			bt_kill(int argc, char **argv);
	int			bt_kill_help(int format, int no_print);
	int			bt_caller(int argc, char **argv);
	int			bt_caller_help(int format, int no_print);
	int			bt_printf(int argc, char **argv);
	int			bt_printf_help(int format, int no_print);
	int			ansic_shouldquote(const char *text);
	size_t		ansic_escape(const char *text, char *out, size_t *out_len, t_escape_mode mode, int *stop);
	int			bt_pwd(int argc, char **argv);
	int			bt_pwd_help(int format, int no_print);
	int			bt_read(int argc, char **argv);
	int			bt_read_help(int format, int no_print);
	int			bt_test(int argc, char **argv);
	int			bt_test_help(int format, int no_print);
	int			bt_bracket_help(int format, int no_print);
	int			bt_true(int argc, char **argv);
	int			bt_true_help(int format, int no_print);
	int			bt_getopts_help(int format, int no_print);
	int			bt_type(int argc, char **argv);
	int			bt_type_help(int format, int no_print);
	int			bt_ulimit(int argc, char **argv);
	int			bt_ulimit_help(int format, int no_print);
	int			bt_umask(int argc, char **argv);
	int			bt_umask_help(int format, int no_print);
	int			bt_unalias(int argc, char **argv);
	int			bt_unalias_help(int format, int no_print);
	int			bt_wait(int argc, char **argv);
	int			bt_wait_help(int format, int no_print);

	//	==== BUILTINS (Special) ====
	int			bt_break(int argc, char **argv);
	int			bt_break_help(int format, int no_print);
	int			bt_continue(int argc, char **argv);
	int			bt_continue_help(int format, int no_print);
	int			bt_dot(int argc, char **argv);
	int			bt_dot_help(int format, int no_print);
	int			bt_source_help(int format, int no_print);
	int			bt_dots(int argc, char **argv);
	int			bt_dots_help(int format, int no_print);
	int			bt_eval(int argc, char **argv);
	int			bt_eval_help(int format, int no_print);
	int			bt_exec(int argc, char **argv);
	int			bt_exec_help(int format, int no_print);
	int			bt_exit(int argc, char **argv);
	int			exit_request(int argc, char **argv);
	int			bt_exit_help(int format, int no_print);
	int			bt_export(int argc, char **argv);
	int			bt_export_help(int format, int no_print);
	int			bt_readonly(int argc, char **argv);
	int			bt_readonly_help(int format, int no_print);
	int			bt_return(int argc, char **argv);
	int			bt_return_help(int format, int no_print);
	int			bt_set(int argc, char **argv);
	int			bt_set_help(int format, int no_print);
	int			bt_shift(int argc, char **argv);
	int			bt_shift_help(int format, int no_print);
	int			bt_times(int argc, char **argv);
	int			bt_times_help(int format, int no_print);
	int			bt_trap(int argc, char **argv);
	int			bt_trap_help(int format, int no_print);
	int			bt_unset(int argc, char **argv);
	int			bt_unset_help(int format, int no_print);

#pragma endregion
