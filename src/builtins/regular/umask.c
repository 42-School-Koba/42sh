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
				"\n"
				"Sets the user file-creation mask to MODE.  If MODE is omitted, prints\n"
				"the current value of the mask.\n"
				"\n"
				"If MODE begins with a digit, it is interpreted as an octal number;\n"
				"otherwise it is a symbolic mode string like that accepted by chmod(1).\n"
				"\n"
				"Options:\n"
				"  -p\tif MODE is omitted, output in a form that may be reused as input\n"
				"  -S\tmakes the output symbolic; otherwise an octal number is output\n"
				"\n"
				"Exit Status:\n"
				"Returns success unless MODE is invalid or an invalid option is given.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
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

	#pragma region "Permissions"

		// r, w y x en las tres clases
		static long perm_bits(char c) {
			if (c == 'r') return (S_IRUSR | S_IRGRP | S_IROTH);
			if (c == 'w') return (S_IWUSR | S_IWGRP | S_IWOTH);
			if (c == 'x') return (S_IXUSR | S_IXGRP | S_IXOTH);
			return (0);
		}

		// Copia de permisos (g=u): los que tiene ahora esa clase, puestos en las tres
		static long copied_bits(char c, long bits) {
			int shift = 0;

			if (c == 'u') shift = 6;
			if (c == 'g') shift = 3;
			long rwx = (bits >> shift) & 07;
			return ((rwx << 6) | (rwx << 3) | rwx);
		}

	#pragma endregion

	#pragma region "Parse"

		// Sobre los permisos que se conceden (el complemento de la máscara), con la gramática de
		// los modos de chmod en POSIX: cláusulas [ugoa]* seguidas de una o más acciones, cada una
		// [+-=] con [rwx]* o con una copia de otra clase (u, g u o), separadas por comas:
		// u=r+w, g=u, o+rwx-u. bash solo admite una acción por cláusula y sin copias. -1 si no vale
		static long parse_symbolic_mode(const char *mode, long bits) {
			const char *s = mode;

			while (1) {
				long who = 0;

				for (; *s && strchr("agou", *s); ++s) {
					if (*s == 'u') who |= S_IRWXU;
					if (*s == 'g') who |= S_IRWXG;
					if (*s == 'o') who |= S_IRWXO;
					if (*s == 'a') who |= S_IRWXU | S_IRWXG | S_IRWXO;
				}

				if (*s != '+' && *s != '-' && *s != '=') {
					// Con %.1s, el final del texto (u=r,) no escribe un byte nulo
					error_print("umask: `%.1s': invalid symbolic mode operator", s);
					return (-1);
				}

				while (*s == '+' || *s == '-' || *s == '=') {
					char op = *s++;
					long perm = 0;

					if (*s && strchr("ugo", *s))	perm = copied_bits(*s++, bits);
					else							for (; *s && strchr("rwx", *s); ++s) perm |= perm_bits(*s);

					if (who) perm &= who;
					if (op == '+') bits |= perm;
					if (op == '-') bits &= ~perm;
					if (op == '=') {
						long affected = who;
						if (!affected) affected = S_IRWXU | S_IRWXG | S_IRWXO;
						bits = (bits & ~affected) | perm;
					}
				}

				if (*s && *s != ',') {
					error_print("umask: `%c': invalid symbolic mode character", *s);
					return (-1);
				}
				if (!*s) break;
				s++;
			}

			return (bits);
		}

	#pragma endregion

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
