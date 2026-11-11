#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

	#include <sys/stat.h>
	#include <ctype.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_umask_help(int format, int no_print) {
			char *name = "umask";
			char *syntax = "umask [-p] [-S] [mode]";
			char *description = "Display or set file mode mask.";
			char *msg =
				"    Sets the user file-creation mask to MODE.  If MODE is omitted, prints\n"
				"    the current value of the mask.\n\n"

				"    If MODE begins with a digit, it is interpreted as an octal number;\n"
				"    otherwise it is a symbolic mode string like that accepted by chmod(1).\n\n"

				"    Options:\n"
				"      -p        if MODE is omitted, output in a form that may be reused as input\n"
				"      -S        makes the output symbolic; otherwise an octal number is output\n\n"

				"    Exit Status:\n"
				"      Returns success unless MODE is invalid or an invalid option is given.\n";

			if (!no_print) print(STDOUT_FILENO, NULL, P_RESET);

				if (format == HELP_SYNTAX) {
					print(STDOUT_FILENO, ft_strjoin(name, ": ",   J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(syntax, "\n", J_FREE_NONE), P_FREE_JOIN);
				}

				if (format == HELP_DESCRIPTION) {
					print(STDOUT_FILENO, ft_strjoin(name, " - ",       J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(description, "\n", J_FREE_NONE), P_FREE_JOIN);
				}

				if (format == HELP_NORMAL) {
					print(STDOUT_FILENO, ft_strjoin(name, ": ",                      J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(syntax, "\n",                    J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(msg, "\n",                       J_FREE_NONE), P_FREE_JOIN);
				}

				if (format == HELP_MANPAGE) {
					print(STDOUT_FILENO, "NAME\n",                                                 P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", name, " - ",         J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(description, "\n\n",             J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, "SYNOPSYS\n",                                             P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", syntax, "\n\n",      J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, "DESCRIPTION\n",                                          P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(msg, "\n\n",                     J_FREE_NONE), P_FREE_JOIN);
					print(STDOUT_FILENO, "SEE ALSO\n    42sh(1)\n\n",                              P_JOIN);
				}

			if (!no_print) print(STDOUT_FILENO, NULL, P_PRINT);

			return (0);
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"umask 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Octal"

	// Como read_octal de bash: solo dígitos octales y como mucho 07777. -1 si no vale
	static long read_octal(const char *text) {
		long	value = 0;
		int		digits = 0;

		for (; *text >= '0' && *text <= '7'; ++text, ++digits) {
			value = value * 8 + (*text - '0');
			if (value > 07777) return (-1);
		}

		if (!digits || *text) return (-1);
		return (value);
	}

#pragma endregion

#pragma region "Symbolic"

	// Como parse_symbolic_mode de bash, sobre los permisos que se conceden (el complemento de la
	// máscara): cláusulas [ugoa]*[+-=][rwx]* separadas por comas. -1 si no vale
	static long parse_symbolic_mode(const char *mode, long bits) {
		const char *s = mode;

		while (1) {
			long who = 0, perm = 0;

			for (; *s && strchr("agou", *s); ++s) {
				if (*s == 'u') who |= S_IRWXU;
				if (*s == 'g') who |= S_IRWXG;
				if (*s == 'o') who |= S_IRWXO;
				if (*s == 'a') who |= S_IRWXU | S_IRWXG | S_IRWXO;
			}

			char op = *s;
			if (op != '+' && op != '-' && op != '=') {
				error_print("umask: `%c': invalid symbolic mode operator", op);
				return (-1);
			}
			s++;

			for (; *s && strchr("rwx", *s); ++s) {
				if (*s == 'r') perm |= S_IRUSR | S_IRGRP | S_IROTH;
				if (*s == 'w') perm |= S_IWUSR | S_IWGRP | S_IWOTH;
				if (*s == 'x') perm |= S_IXUSR | S_IXGRP | S_IXOTH;
			}

			if (*s && *s != ',') {
				error_print("umask: `%c': invalid symbolic mode character", *s);
				return (-1);
			}

			if (who) perm &= who;
			if (op == '+') bits |= perm;
			if (op == '-') bits &= ~perm;
			if (op == '=') {
				if (!who) who = S_IRWXU | S_IRWXG | S_IRWXO;
				bits = (bits & ~who) | perm;
			}

			if (!*s) break;
			s++;
		}

		return (bits);
	}

	// u=rwx,g=rx,o=rx: los permisos que la máscara deja
	static void print_symbolic(mode_t mask) {
		char	text[32];
		int		i = 0;

		const char *who[3] = {"u=", ",g=", ",o="};
		for (int shift = 6, n = 0; shift >= 0; shift -= 3, ++n) {
			for (const char *c = who[n]; *c; ++c) text[i++] = *c;
			if (!(mask & (04 << shift))) text[i++] = 'r';
			if (!(mask & (02 << shift))) text[i++] = 'w';
			if (!(mask & (01 << shift))) text[i++] = 'x';
		}
		text[i] = '\0';

		printf("%s\n", text);
	}

#pragma endregion

#pragma region "Umask"

	// Como umask_builtin de bash: con un modo lo aplica (y con -S lo escribe); sin él, escribe la
	// máscara en octal, simbólica con -S, y como orden reutilizable con -p. Lo que sobra se ignora
	int bt_umask(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "pS", NULL, long_opts, "umask [-p] [-S] [mode]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_umask_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		int symbolic = has_option(result, 'S', 0);
		int reusable = has_option(result, 'p', 0);

		mode_t mask = umask(022);
		umask(mask);

		if (result->argc) {
			const char *mode = result->argv[0];
			long value = 0;

			if (isdigit((unsigned char)mode[0])) {
				value = read_octal(mode);
				if (value < 0) error_print("umask: %s: octal number out of range", mode);
			} else {
				value = parse_symbolic_mode(mode, ~mask & 0777);
				if (value >= 0) value = ~value & 0777;
			}
			free_options(result);
			if (value < 0) return (1);

			mask = (mode_t)value;
			umask(mask);
			if (symbolic) print_symbolic(mask);
		} else {
			free_options(result);
			if (reusable) printf("umask%s ", (symbolic) ? " -S" : "");
			if (symbolic)	print_symbolic(mask);
			else			printf("%04lo\n", (unsigned long)mask);
		}

		if (fflush(stdout) || ferror(stdout)) {
			error_print("umask: write error: %s", strerror(errno));
			clearerr(stdout);
			return (1);
		}

		return (0);
	}

#pragma endregion
