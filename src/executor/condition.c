#pragma region "Includes"

	#include "executor/executor.h"
	#include "expansion/expansion.h"
	#include "expansion/pattern.h"
	#include "internal/error.h"
	#include "internal/options.h"
	#include "internal/shell.h"

	#include <errno.h>
	#include <fcntl.h>
	#include <limits.h>
	#include <stdlib.h>
	#include <string.h>
	#include <sys/stat.h>
	#include <unistd.h>

#pragma endregion

#pragma region "Operators"

	// Los operadores de test y de [[ ]], como test_unop y test_binop de bash
	int condition_is_unary(const char *op) {
		if (!op || op[0] != '-' || !op[1] || op[2]) return (0);
		return (strchr("abcdefghknoprstuvwxzGLNORS", op[1]) != NULL);
	}

	int condition_is_binary(const char *op) {
		static const char *operators[] = {
			"=", "==", "!=", "<", ">", "-nt", "-ot", "-ef", "-eq", "-ne", "-lt", "-le", "-gt", "-ge", NULL
		};

		if (!op) return (0);
		for (int i = 0; operators[i]; ++i) {
			if (!strcmp(op, operators[i])) return (1);
		}
		return (0);
	}

#pragma endregion

#pragma region "Files"

	#pragma region "Device"

		// /dev/fd/N y /dev/stdin, /dev/stdout y /dev/stderr: el descriptor del propio shell, como
		// sh_stat de bash. Devuelve el descriptor, o -1 si la ruta no es de esas
		static int device_descriptor(const char *path, int *invalid) {
			long number = 0;

			*invalid = 0;
			if (!strncmp(path, "/dev/fd/", 8)) {
				if (executor_number(path + 8, &number) && number >= 0 && number <= INT_MAX) return ((int)number);
				*invalid = 1;
				return (-1);
			}
			if (!strcmp(path, "/dev/stdin"))	return (STDIN_FILENO);
			if (!strcmp(path, "/dev/stdout"))	return (STDOUT_FILENO);
			if (!strcmp(path, "/dev/stderr"))	return (STDERR_FILENO);
			return (-1);
		}

	#pragma endregion

	#pragma region "Stat"

		// stat de una ruta, salvo las del descriptor, que miran el abierto en el shell
		static int file_stat(const char *path, struct stat *info) {
			int invalid = 0;
			int fd = device_descriptor(path, &invalid);

			if (!*path || invalid) return (errno = ENOENT, -1);
			if (fd < 0) return (stat(path, info));
			if (fstat(fd, info) == 0 || errno != EBADF) return (0);
			return (errno = ENOENT, -1);
		}

	#pragma endregion

	#pragma region "Access"

		#pragma region "Group"

			// El grupo efectivo o uno de los suplementarios
			static int group_member(gid_t gid) {
				gid_t	groups[NGROUPS_MAX];
				int		count = getgroups(NGROUPS_MAX, groups);

				if (gid == getegid()) return (1);
				for (int i = 0; i < count; ++i) {
					if (groups[i] == gid) return (1);
				}
				return (0);
			}

		#pragma endregion

		#pragma region "Mode"

			// Los permisos de una ruta de descriptor, con los bits de su stat, como sh_stataccess de
			// bash: root lee y escribe todo y ejecuta si hay algún bit de ejecución
			static int mode_access(const char *path, int mode) {
				struct stat info;

				if (file_stat(path, &info)) return (0);
				if (geteuid() == 0) {
					if (!(mode & X_OK)) return (1);
					if (info.st_mode & (S_IXUSR | S_IXGRP | S_IXOTH)) return (1);
				}
				if (info.st_uid == geteuid())		mode <<= 6;
				else if (group_member(info.st_gid))	mode <<= 3;
				return ((info.st_mode & mode) != 0);
			}

		#pragma endregion

		// Permisos con los identificadores efectivos. root solo puede ejecutar si hay algún bit de
		// ejecución o es un directorio
		static int file_access(const char *path, int mode) {
			struct stat	info;
			int			invalid = 0;

			if (device_descriptor(path, &invalid) >= 0 || invalid) return (mode_access(path, mode));
			if (!*path || faccessat(AT_FDCWD, path, mode, AT_EACCESS)) return (0);
			if (geteuid() != 0 || mode != X_OK) return (1);
			if (stat(path, &info)) return (0);
			return (S_ISDIR(info.st_mode) || (info.st_mode & (S_IXUSR | S_IXGRP | S_IXOTH)));
		}

	#pragma endregion

	#pragma region "Time"

		// 1 si a es posterior a b, con nanosegundos
		static int time_after(const struct timespec *a, const struct timespec *b) {
			if (a->tv_sec != b->tv_sec) return (a->tv_sec > b->tv_sec);
			return (a->tv_nsec > b->tv_nsec);
		}

	#pragma endregion

	#pragma region "Compare"

		// -nt y -ot: un fichero que existe es más nuevo que uno que no. -ef: el mismo i-nodo
		static int file_compare(const char *left, const char *op, const char *right) {
			struct stat	first, second;
			int			has_first = (file_stat(left, &first) == 0);
			int			has_second = (file_stat(right, &second) == 0);

			if (!strcmp(op, "-ef")) return (has_first && has_second && first.st_dev == second.st_dev && first.st_ino == second.st_ino);
			if (!strcmp(op, "-nt")) return (has_first && (!has_second || time_after(&first.st_mtim, &second.st_mtim)));
			return (has_second && (!has_first || time_after(&second.st_mtim, &first.st_mtim)));
		}

	#pragma endregion

#pragma endregion

#pragma region "Unary"

	#pragma region "Option"

		// -o: solo las opciones de set -o
		static int option_enabled(const char *name) {
			const char	*option = NULL;
			int			type = 0;

			for (size_t i = 0; (option = option_name(i, &type)); ++i) {
				if (type == O_SET && !strcmp(option, name)) return (option_get(name) == 1);
			}
			return (0);
		}

	#pragma endregion

	#pragma region "Terminal"

		// -t: un número de descriptor abierto en un terminal
		static int is_terminal(const char *text) {
			long fd = 0;

			if (!executor_number(text, &fd) || fd < 0 || fd > INT_MAX) return (0);
			return (isatty((int)fd));
		}

	#pragma endregion

	#pragma region "Test"

		// Un operador de condition_is_unary sobre su argumento. Devuelve 1 si se cumple
		int condition_unary(const char *op, const char *arg) {
			struct stat	info;
			int			exists = 0;

			switch (op[1]) {
				case 'n':	return (arg[0] != '\0');
				case 'z':	return (arg[0] == '\0');
				case 'o':	return (option_enabled(arg));
				case 't':	return (is_terminal(arg));
				case 'v':	return (parameter_is_set(arg, 0, !shell.options.assoc_expand_once));
				case 'R':	return (parameter_is_set(arg, 1, 0));
				case 'r':	return (file_access(arg, R_OK));
				case 'w':	return (file_access(arg, W_OK));
				case 'x':	return (file_access(arg, X_OK));
				case 'h':
				case 'L':	return (arg[0] && lstat(arg, &info) == 0 && S_ISLNK(info.st_mode));
				default:	break;
			}

			exists = (file_stat(arg, &info) == 0);
			if (!exists) return (0);

			switch (op[1]) {
				case 'a':
				case 'e':	return (1);
				case 'f':	return (S_ISREG(info.st_mode));
				case 'd':	return (S_ISDIR(info.st_mode));
				case 'b':	return (S_ISBLK(info.st_mode));
				case 'c':	return (S_ISCHR(info.st_mode));
				case 'p':	return (S_ISFIFO(info.st_mode));
				case 'S':	return (S_ISSOCK(info.st_mode));
				case 's':	return (info.st_size > 0);
				case 'g':	return ((info.st_mode & S_ISGID) != 0);
				case 'u':	return ((info.st_mode & S_ISUID) != 0);
				case 'k':	return ((info.st_mode & S_ISVTX) != 0);
				case 'O':	return (geteuid() == info.st_uid);
				case 'G':	return (getegid() == info.st_gid);
				case 'N':	return (time_after(&info.st_mtim, &info.st_atim));
				default:	return (0);
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "Binary"

	#pragma region "Arithmetic"

		// Los dos lados de -eq y compañía. En [[ ]] son expresiones aritméticas, y si una falla la
		// comparación es falsa; en test, enteros, y si no lo son es un error. Devuelve 0, 1 si es
		// falsa y -1 si es un error
		static int arith_operands(const char *left, const char *right, int flags, const char *command, long *first, long *second) {
			if (flags & CONDITION_ARITH) {
				if (arith_evaluate(left, command, first))	return (1);
				if (arith_evaluate(right, command, second))	return (1);
				return (0);
			}

			if (!executor_number(left, first)) {
				error_print("%s: %s: integer expression expected", command, left);
				return (-1);
			}
			if (!executor_number(right, second)) {
				error_print("%s: %s: integer expression expected", command, right);
				return (-1);
			}
			return (0);
		}

		static int arith_compare(const char *left, const char *op, const char *right, int flags, const char *command) {
			long	first = 0, second = 0;
			int		failed = arith_operands(left, right, flags, command, &first, &second);

			if (failed < 0) return (-1);
			if (failed)		return (0);
			if (!strcmp(op, "-eq")) return (first == second);
			if (!strcmp(op, "-ne")) return (first != second);
			if (!strcmp(op, "-lt")) return (first < second);
			if (!strcmp(op, "-le")) return (first <= second);
			if (!strcmp(op, "-gt")) return (first > second);
			return (first >= second);
		}

	#pragma endregion

	#pragma region "Strings"

		// =, == y != comparan cadenas, o en [[ ]] con el de la derecha como patrón, con extglob
		// siempre y nocasematch. < y > usan el orden del locale en [[ ]] y el de los bytes en test
		static int string_compare(const char *left, const char *op, const char *right, int flags) {
			int equal = 0;

			if (op[0] == '<' || op[0] == '>') {
				int order = 0;
				if (flags & CONDITION_LOCALE)	order = strcoll(left, right);
				else							order = strcmp(left, right);
				if (op[0] == '<') return (order < 0);
				return (order > 0);
			}

			if (flags & CONDITION_PATTERN) {
				int pattern_flags = PATTERN_EXTGLOB;
				if (shell.options.nocasematch) pattern_flags |= PATTERN_CASEFOLD;
				equal = pattern_match(right, left, pattern_flags);
			}
			else equal = !strcmp(left, right);

			if (op[0] == '!') return (!equal);
			return (equal);
		}

	#pragma endregion

	#pragma region "Test"

		// Un operador de condition_is_binary. Devuelve 1 si se cumple, 0 si no y -1 si es un error,
		// ya avisado con command como prefijo
		int condition_binary(const char *left, const char *op, const char *right, int flags, const char *command) {
			if (op[0] != '-') return (string_compare(left, op, right, flags));
			if (!strcmp(op, "-nt") || !strcmp(op, "-ot") || !strcmp(op, "-ef")) return (file_compare(left, op, right));
			return (arith_compare(left, op, right, flags, command));
		}

	#pragma endregion

#pragma endregion
