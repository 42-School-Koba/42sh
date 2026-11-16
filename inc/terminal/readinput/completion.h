#pragma once

#pragma region "Includes"

	#include "parser/lexer.h"

	#include <stddef.h>

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		// Qué se completa en la palabra del cursor
		typedef enum e_complete_kind {
			COMPLETE_COMMAND,			// nombre de comando
			COMPLETE_FILE,				// cualquier fichero
			COMPLETE_EXECUTABLE,		// ejecutables y directorios: nombre de comando con /
			COMPLETE_DIRECTORY,			// solo directorios, como en cd
			COMPLETE_VARIABLE,			// detrás de $
			COMPLETE_BRACE,				// detrás de ${
			COMPLETE_USER,				// detrás de ~
			COMPLETE_HOSTNAME,			// detrás de @, con hostcomplete
			COMPLETE_VARIABLE_NAME,		// nombres de variables, como en unset
			COMPLETE_ALIAS,
			COMPLETE_BUILTIN,
			COMPLETE_SET_OPTION,		// detrás de set -o
			COMPLETE_SHOPT_OPTION,
			COMPLETE_BUILTIN_OPTION		// -X de la línea de sintaxis del builtin
		} t_complete_kind;

		// Acciones del autocompletado programable (-A de compgen y complete), en el orden en que
		// bash las genera
		typedef enum e_comp_action {
			CA_ALIAS		= 1 << 0,
			CA_ARRAYVAR		= 1 << 1,
			CA_BINDING		= 1 << 2,
			CA_BUILTIN		= 1 << 3,
			CA_DISABLED		= 1 << 4,
			CA_ENABLED		= 1 << 5,
			CA_EXPORT		= 1 << 6,
			CA_FUNCTION		= 1 << 7,
			CA_HELPTOPIC	= 1 << 8,
			CA_HOSTNAME		= 1 << 9,
			CA_JOB			= 1 << 10,
			CA_KEYWORD		= 1 << 11,
			CA_RUNNING		= 1 << 12,
			CA_SETOPT		= 1 << 13,
			CA_SHOPT		= 1 << 14,
			CA_SIGNAL		= 1 << 15,
			CA_STOPPED		= 1 << 16,
			CA_VARIABLE		= 1 << 17,
			CA_COMMAND		= 1 << 18,
			CA_FILE			= 1 << 19,
			CA_USER			= 1 << 20,
			CA_GROUP		= 1 << 21,
			CA_SERVICE		= 1 << 22,
			CA_DIRECTORY	= 1 << 23
		} t_comp_action;

		// Opciones -o del autocompletado programable
		typedef enum e_comp_option {
			COPT_BASHDEFAULT	= 1 << 0,
			COPT_DEFAULT		= 1 << 1,
			COPT_DIRNAMES		= 1 << 2,
			COPT_FILENAMES		= 1 << 3,
			COPT_NOQUOTE		= 1 << 4,
			COPT_NOSORT			= 1 << 5,
			COPT_NOSPACE		= 1 << 6,
			COPT_PLUSDIRS		= 1 << 7
		} t_comp_option;

	#pragma endregion

	#pragma region "Structures"

		// Una especificación de autocompletado, como COMPSPEC de bash: lo que dicen las opciones
		// de compgen y complete
		typedef struct s_compspec {
			unsigned int	actions;		// t_comp_action
			unsigned int	options;		// t_comp_option
			char			*globpat;		// -G
			char			*words;			// -W
			char			*prefix;		// -P
			char			*suffix;		// -S
			char			*funcname;		// -F
			char			*command;		// -C
			char			*filterpat;		// -X
		} t_compspec;

		// La línea que se completa, para -F y -C: la orden, la palabra y la anterior
		typedef struct s_comp_line {
			const char		*command;
			const char		*word;
			const char		*previous;
			const char		*builtin;		// compgen, que avisa de que -F y -C no van como en el Tab
		} t_comp_line;

		// La orden del cursor partida en palabras, para COMP_WORDS
		typedef struct s_comp_words {
			char			**words;
			int				count;
			int				cword;			// la palabra del cursor (COMP_CWORD)
			size_t			start;			// la orden en la línea
			size_t			end;
			size_t			word_start;		// dónde empieza la palabra del cursor
		} t_comp_words;

		// La palabra que se completa. Se sustituye el buffer desde start hasta el cursor
		typedef struct s_completion {
			t_complete_kind	kind;
			size_t			start;
			char			*prefix;		// lo ya escrito desde start, sin comillas
			char			*directory;		// en ficheros, directorio expandido donde se busca, o NULL
			char			*command;		// comando de la orden, para los argumentos de los builtins
			t_quote			start_quote;	// comilla abierta en start
			t_quote			end_quote;		// comilla abierta en el cursor
			int				word_start;		// start es el principio de la palabra
			char			*glob;			// la palabra como patrón, si tiene comodines sin comillas
			size_t			glob_start;		// dónde empieza esa palabra
			int				raw;			// autocompletado programable sin -o filenames: tal cual
			int				nospace;		// -o nospace: sin espacio detrás de la única opción
			char			*rewrite;		// direxpand: el directorio que sustituye al escrito, o NULL
		} t_completion;

		typedef struct s_match {
			char			*name;
			int				directory;
		} t_match;

		typedef struct s_matches {
			t_match			*items;
			size_t			count;
			size_t			capacity;
		} t_matches;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	// Contexto
	int		completion_context(const char *line, size_t cursor, t_completion *completion);
	void	completion_free(t_completion *completion);

	// Opciones
	void	matches_collect(const t_completion *completion, t_matches *matches);
	int		matches_collect_interruptible(const t_completion *completion, t_matches *matches);
	void	command_cache_clear(void);
	void	matches_free(t_matches *matches);
	void	matches_append(t_matches *matches, const char *name, int directory);
	void	matches_sort(t_matches *matches);
	void	matches_action(t_matches *matches, t_comp_action action, const char *word);
	void	matches_paths(t_matches *matches, const char *word, int directories);
	void	matches_fignore(t_matches *matches);

	// Autocompletado programable. -D, -E e -I se guardan con los nombres de bash
	#define COMPSPEC_DEFAULT	"_DefaultCmD_"
	#define COMPSPEC_EMPTY		"_EmptycmD_"
	#define COMPSPEC_INITIAL	"_InitialWorD_"

	t_compspec	*compspec_find(const char *name);
	int		compspec_set(const char *name, const t_compspec *spec);
	int		compspec_remove(const char *name);
	void	compspec_clear(void);
	const char	**compspec_names(size_t *count);
	unsigned int	*compspec_current_options(void);
	void	compspec_set_current_options(unsigned int *options);
	int		compspec_retry(void);
	char	*compspec_print(const char *name, const t_compspec *spec);
	char	*compspec_print_options(const char *name, unsigned int options);
	int		compspec_copy(t_compspec *target, const t_compspec *source);
	int		compline_split(const char *line, size_t cursor, t_comp_words *words);
	const char	*completion_word_breaks(void);
	void	compline_free(t_comp_words *words);
	char	*compline_dequote(const char *text, size_t len);
	void	compline_bind(const char *line, size_t cursor, const t_comp_words *words, int type);
	void	compline_unbind(void);
	int		compspec_action(const char *name, unsigned int *action);
	int		compspec_option(const char *name, unsigned int *option);
	const char	*compspec_option_name(size_t index, unsigned int *option);
	int		compspec_parse_flag(t_compspec *spec, char flag, const char *value, const char *builtin);
	void	compspec_free(t_compspec *spec);
	char	**compspec_generate(const t_compspec *spec, const t_comp_line *line, size_t *count);

#pragma endregion
