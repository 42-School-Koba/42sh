#pragma once

#pragma region "Includes"

	#include <stddef.h>
	#include <wchar.h>

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		typedef enum e_pattern_flags {
			PATTERN_DEFAULT		= 0,
			PATTERN_CASEFOLD	= 1 << 0,	// sin distinguir mayúsculas (nocaseglob, nocasematch)
			PATTERN_EXTGLOB		= 1 << 1,	// ?() *() +() @() !()
			PATTERN_PERIOD		= 1 << 2	// un punto al principio solo coincide con un punto escrito
		} t_pattern_flags;

	#pragma endregion

	#pragma region "Structures"

		// Un patrón con barras: \x es x literal. Los caracteres se comparan como caracteres
		// anchos del locale; un byte que no forma un carácter válido cuenta como uno
		typedef struct s_pattern {
			wchar_t		*text;
			size_t		len;
			int			flags;			// PATTERN_*
			int			extended;		// tiene algún patrón de extglob
			size_t		plain_from;		// desde aquí no queda ningún patrón de extglob
			int			too_deep;		// más de PATTERN_MAX_NESTING de extglob anidados
			long		fixed;			// caracteres que ocupa siempre, o -1 si tiene * o extglob
		} t_pattern;

		// Una cadena en caracteres anchos con el byte en que empieza cada uno: offsets tiene len + 1
		// elementos y el último es la longitud en bytes
		typedef struct s_subject {
			wchar_t		*text;
			size_t		*offsets;
			size_t		len;
		} t_subject;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	// Motor (pattern.c)
	t_pattern	*pattern_compile(const char *pattern, int flags);
	int			pattern_test(const t_pattern *pattern, const char *string, size_t len);
	int			pattern_test_range(const t_pattern *pattern, const t_subject *subject, size_t start, size_t end);
	int			subject_init(t_subject *subject, const char *string, size_t len);
	void		subject_free(t_subject *subject);
	void		pattern_free(t_pattern *pattern);
	int			pattern_match(const char *pattern, const char *string, int flags);
	int			pattern_has_magic(const char *pattern, int extglob);
	char		*pattern_unescape(const char *pattern, size_t len);

	// Rutas (glob.c). Devuelve los nombres ordenados, o NULL si no hay ninguno
	char		**glob_paths(const char *pattern, int *count);

#pragma endregion
