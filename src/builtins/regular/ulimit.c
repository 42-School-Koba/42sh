#pragma region "Includes"

	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"
	#include "internal/sandbox.h"

	#include <sys/resource.h>
	#include <limits.h>

#pragma endregion

#pragma region "Variables"

	#define LIMIT_SOFT		1
	#define LIMIT_HARD		2
	#define POSIX_BLOCKS	-2						// 1024 bytes, o 512 en modo POSIX, como POSIXBLK de bash
	#define PIPE_SIZE		-1						// -p: no es un límite, es PIPE_BUF

	#define ULIMIT_USAGE	"ulimit [-SHabcdefiklmnpqrstuvxPRT] [limit]"

	// Los de bash en Linux, en su orden: el de ulimit -a
	typedef struct s_limit {
		char		option;
		int			resource;
		int			factor;
		const char	*description;
		const char	*units;
	} t_limit;

	static const t_limit g_limits[] = {
		{	'R',	RLIMIT_RTTIME,		1,				"real-time non-blocking time",	"microseconds"	},
		{	'c',	RLIMIT_CORE,		POSIX_BLOCKS,	"core file size",				"blocks"		},
		{	'd',	RLIMIT_DATA,		1024,			"data seg size",				"kbytes"		},
		{	'e',	RLIMIT_NICE,		1,				"scheduling priority",			NULL			},
		{	'f',	RLIMIT_FSIZE,		POSIX_BLOCKS,	"file size",					"blocks"		},
		{	'i',	RLIMIT_SIGPENDING,	1,				"pending signals",				NULL			},
		{	'l',	RLIMIT_MEMLOCK,		1024,			"max locked memory",			"kbytes"		},
		{	'm',	RLIMIT_RSS,			1024,			"max memory size",				"kbytes"		},
		{	'n',	RLIMIT_NOFILE,		1,				"open files",					NULL			},
		{	'p',	PIPE_SIZE,			512,			"pipe size",					"512 bytes"		},
		{	'q',	RLIMIT_MSGQUEUE,	1,				"POSIX message queues",			"bytes"			},
		{	'r',	RLIMIT_RTPRIO,		1,				"real-time priority",			NULL			},
		{	's',	RLIMIT_STACK,		1024,			"stack size",					"kbytes"		},
		{	't',	RLIMIT_CPU,			1,				"cpu time",						"seconds"		},
		{	'u',	RLIMIT_NPROC,		1,				"max user processes",			NULL			},
		{	'v',	RLIMIT_AS,			1024,			"virtual memory",				"kbytes"		},
		{	'x',	RLIMIT_LOCKS,		1,				"file locks",					NULL			},
		{	0,		0,					0,				NULL,							NULL			}
	};

	// Una opción de recurso con su valor, o NULL para mostrarlo
	typedef struct s_command {
		const t_limit	*limit;
		const char		*value;
	} t_command;

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_ulimit_help(int format, int no_print) {
			char *name = "ulimit";
			char *syntax = ULIMIT_USAGE;
			char *description = "Modify shell resource limits.";
			char *msg =
				"    Provides control over the resources available to the shell and processes\n"
				"    it creates, on systems that allow such control.\n\n"

				"    Options:\n"
				"      -S    use the `soft' resource limit\n"
				"      -H    use the `hard' resource limit\n"
				"      -a    all current limits are reported\n"
				"      -c    the maximum size of core files created\n"
				"      -d    the maximum size of a process's data segment\n"
				"      -e    the maximum scheduling priority (`nice')\n"
				"      -f    the maximum size of files written by the shell and its children\n"
				"      -i    the maximum number of pending signals\n"
				"      -l    the maximum size a process may lock into memory\n"
				"      -m    the maximum resident set size\n"
				"      -n    the maximum number of open file descriptors\n"
				"      -p    the pipe buffer size\n"
				"      -q    the maximum number of bytes in POSIX message queues\n"
				"      -r    the maximum real-time scheduling priority\n"
				"      -s    the maximum stack size\n"
				"      -t    the maximum amount of cpu time in seconds\n"
				"      -u    the maximum number of user processes\n"
				"      -v    the size of virtual memory\n"
				"      -x    the maximum number of file locks\n"
				"      -R    the maximum time a real-time process can run before blocking\n\n"

				"    Not all options are available on all platforms.\n\n"

				"    If LIMIT is given, it is the new value of the specified resource; the\n"
				"    special LIMIT values `soft', `hard', and `unlimited' stand for the\n"
				"    current soft limit, the current hard limit, and no limit, respectively.\n"
				"    Otherwise, the current value of the specified resource is printed.\n"
				"    If no option is given, then -f is assumed.\n\n"

				"    Values are in 1024-byte increments, except for -t, which is in seconds,\n"
				"    -p, which is in increments of 512 bytes, and -u, which is an unscaled\n"
				"    number of processes.\n\n"

				"    Exit Status:\n"
				"      Returns success unless an invalid option is supplied or an error occurs.\n";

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
				"ulimit 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Limits"

	#pragma region "Find"

		static const t_limit *limit_find(char option) {
			for (int i = 0; g_limits[i].option; ++i)
				if (g_limits[i].option == option) return (&g_limits[i]);
			return (NULL);
		}

		static rlim_t limit_factor(const t_limit *limit) {
			if (limit->factor != POSIX_BLOCKS) return ((rlim_t)limit->factor);
			if (shell.options.posix) return (512);
			return (1024);
		}

	#pragma endregion

	#pragma region "Get"

		// -1 con errno si no se puede leer. La de -p es PIPE_BUF, como pipesize de bash
		static int limit_get(const t_limit *limit, rlim_t *soft, rlim_t *hard) {
			if (limit->resource == PIPE_SIZE) {
				*soft = PIPE_BUF;
				*hard = PIPE_BUF;
				return (0);
			}

			struct rlimit rlim;
			if (getrlimit(limit->resource, &rlim) < 0) return (-1);
			*soft = rlim.rlim_cur;
			*hard = rlim.rlim_max;
			return (0);
		}

	#pragma endregion

	#pragma region "Print"

		// Como printone de bash: con varias, cada una con su descripción y sus unidades
		static void limit_print(const t_limit *limit, rlim_t value, int described) {
			if (described) {
				char units[64];
				if (limit->units)	snprintf(units, sizeof(units), "(%s, -%c) ", limit->units, limit->option);
				else				snprintf(units, sizeof(units), "(-%c) ", limit->option);
				printf("%-20s %20s", limit->description, units);
			}
			if (value == RLIM_INFINITY)	printf("unlimited\n");
			else						printf("%llu\n", (unsigned long long)(value / limit_factor(limit)));
		}

		// ulimit -a. Los argumentos que sobran no cuentan, como en bash
		static int limits_print_all(int mode) {
			for (int i = 0; g_limits[i].option; ++i) {
				rlim_t soft = 0, hard = 0;
				if (!limit_get(&g_limits[i], &soft, &hard))	limit_print(&g_limits[i], (mode & LIMIT_SOFT) ? soft : hard, 1);
				else if (errno != EINVAL)					error_print("ulimit: %s: cannot get limit: %s", g_limits[i].description, strerror(errno));
			}
			return (builtin_write_check("ulimit", 0));
		}

	#pragma endregion

	#pragma region "Parse"

		// Como all_digits de bash: también la cadena vacía, que vale 0
		static int all_digits(const char *text) {
			for (; *text; ++text)
				if (!isdigit((unsigned char)*text)) return (0);
			return (1);
		}

		static void invalid_number(const char *text) {
			const char *message = "invalid number";

			if (text[0] == '0' && isdigit((unsigned char)text[1]))	message = "invalid octal number";
			else if (text[0] == '0' && text[1] == 'x')				message = "invalid hex number";
			error_print("ulimit: %s: %s", text, message);
		}

		// El valor nuevo, en las unidades del recurso. Sin comprobar el desbordamiento de las
		// cifras, como string_to_rlimtype; sí el de multiplicar por las unidades. -1 si no vale
		static int limit_parse(const t_limit *limit, const char *text, rlim_t soft, rlim_t hard, rlim_t *value) {
			if (!strcmp(text, "hard"))		return (*value = hard, 0);
			if (!strcmp(text, "soft"))		return (*value = soft, 0);
			if (!strcmp(text, "unlimited"))	return (*value = RLIM_INFINITY, 0);
			if (!all_digits(text)) {
				invalid_number(text);
				return (-1);
			}

			rlim_t number = 0;
			for (const char *digit = text; *digit; ++digit) number = number * 10 + (rlim_t)(*digit - '0');

			rlim_t factor = limit_factor(limit);
			*value = number * factor;
			if (*value / factor != number) {
				error_print("ulimit: %s: limit out of range", text);
				return (-1);
			}
			return (0);
		}

	#pragma endregion

	#pragma region "Set"

		// Como set_limit de bash: sin ser root, unlimited sin -H sube el blando hasta el duro
		static int limit_set(const t_limit *limit, rlim_t value, int mode) {
			if (limit->resource == PIPE_SIZE) return (errno = EINVAL, -1);

			struct rlimit rlim;
			if (getrlimit(limit->resource, &rlim) < 0) return (-1);
			if (geteuid() != 0 && value == RLIM_INFINITY && !(mode & LIMIT_HARD) && rlim.rlim_cur <= rlim.rlim_max)
				value = rlim.rlim_max;
			if (mode & LIMIT_SOFT) rlim.rlim_cur = value;
			if (mode & LIMIT_HARD) rlim.rlim_max = value;

			sandbox_rlimit(limit->resource, &rlim);
			if (!sandbox_rlimit_allowed(limit->resource)) return (-1);
			return (setrlimit(limit->resource, &rlim));
		}

	#pragma endregion

	#pragma region "Command"

		// Muestra o cambia un recurso, como ulimit_internal de bash. Sin -S ni -H, se muestra el
		// blando y se cambian los dos
		static int limit_command(const t_command *command, int mode, int described) {
			const t_limit *limit = command->limit;

			if (!mode && command->value)	mode = LIMIT_SOFT | LIMIT_HARD;
			if (!mode)						mode = LIMIT_SOFT;

			rlim_t soft = 0, hard = 0;
			if (limit_get(limit, &soft, &hard) < 0) {
				error_print("ulimit: %s: cannot get limit: %s", limit->description, strerror(errno));
				return (1);
			}
			if (!command->value) {
				limit_print(limit, (mode & LIMIT_SOFT) ? soft : hard, described);
				return (0);
			}

			rlim_t value = 0;
			if (limit_parse(limit, command->value, soft, hard, &value)) return (1);
			if (limit_set(limit, value, mode) < 0) {
				error_print("ulimit: %s: cannot modify limit: %s", limit->description, strerror(errno));
				return (1);
			}
			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Ulimit"

	#pragma region "Options"

		// Una opción no válida: el error y el uso de bash, y 2
		static int invalid_option(char option) {
			error_print("ulimit: -%c: invalid option", option);
			dprintf(STDERR_FILENO, "ulimit: usage: %s\n", ULIMIT_USAGE);
			return (2);
		}

		// Como internal_getopt con las opciones de recurso seguidas de ;: el valor puede ir pegado
		// (-n100) o en la palabra siguiente si no parece otra opción, y si no falta. -a, -S y -H
		// son modificadores. Devuelve el índice del primer operando, o -1 con *status si acaba
		static int parse_arguments(char **argv, t_command *commands, int *count, int *mode, int *all, int *status) {
			int i = 1;

			while (argv[i] && argv[i][0] == '-' && argv[i][1]) {
				const char *word = argv[i];
				if (!strcmp(word, "--"))		return (i + 1);
				if (!strcmp(word, "--help"))	return (*status = bt_ulimit_help(HELP_NORMAL, 0), -1);
				if (!strcmp(word, "--version"))	return (*status = version(), -1);

				i++;
				for (int sp = 1; word[sp]; ++sp) {
					char option = word[sp];
					if (option == 'a') { *all = 1; continue; }
					if (option == 'S') { *mode |= LIMIT_SOFT; continue; }
					if (option == 'H') { *mode |= LIMIT_HARD; continue; }

					const t_limit *limit = limit_find(option);
					if (!limit) return (*status = invalid_option(option), -1);

					const char *value = NULL;
					if (word[sp + 1])											value = word + sp + 1;
					else if (argv[i] && (argv[i][0] != '-' || !argv[i][1]))	value = argv[i++];
					commands[*count].limit = limit;
					commands[(*count)++].value = value;
					break;
				}
			}
			return (i);
		}

	#pragma endregion

	int bt_ulimit(int argc, char **argv) {
		t_command	*commands = calloc((size_t)argc + 1, sizeof(t_command));
		int			count = 0, mode = 0, all = 0, status = 0;

		int first = parse_arguments(argv, commands, &count, &mode, &all, &status);
		if (first < 0) return (free(commands), status);
		if (all) {
			if (!mode) mode = LIMIT_SOFT;
			return (free(commands), limits_print_all(mode));
		}

		// ulimit algo es ulimit -f algo. Y como pide POSIX, si la última opción no tiene valor
		// y queda un operando, es su valor
		if (!count) {
			commands[count].limit = limit_find('f');
			if (argv[first]) commands[count].value = argv[first++];
			count++;
		}
		if (argv[first] && !commands[count - 1].value) commands[count - 1].value = argv[first];

		for (int i = 0; i < count && !status; ++i) status = limit_command(&commands[i], mode, count > 1);

		// Como bash, solo ulimit -a avisa de un error de escritura
		fflush(stdout);
		clearerr(stdout);
		print_take_failure();
		return (free(commands), status);
	}

#pragma endregion
