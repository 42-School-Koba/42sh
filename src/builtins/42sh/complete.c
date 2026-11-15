#pragma region "Includes"

	#include "terminal/readinput/completion.h"
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

	#include <stdio.h>
	#include <unistd.h>

#pragma endregion

#pragma region "Help / Version (complete)"

	#pragma region "Help"

		int bt_complete_help(int format, int no_print) {
			char *name = "complete";
			char *syntax = "complete [-abcdefgjksuv] [-pr] [-DEI] [-o option] [-A action] [-G globpat] [-W wordlist] [-F function] [-C command] [-X filterpat] [-P prefix] [-S suffix] [name ...]";
			char *description = "Specify how arguments are to be completed by Readline.";
			char *msg =
				"\n"
				"For each NAME, specify how arguments are to be completed.  If no options\n"
				"are supplied, existing completion specifications are printed in a way that\n"
				"allows them to be reused as input.\n"
				"\n"
				"Options:\n"
				"  -p\tprint existing completion specifications in a reusable format\n"
				"  -r\tremove a completion specification for each NAME, or, if no\n"
				"\t\tNAMEs are supplied, all completion specifications\n"
				"  -D\tapply the completions and actions as the default for commands\n"
				"\t\twithout any specific completion defined\n"
				"  -E\tapply the completions and actions to \"empty\" commands --\n"
				"\t\tcompletion attempted on a blank line\n"
				"  -I\tapply the completions and actions to the initial (usually the\n"
				"\t\tcommand) word\n"
				"\n"
				"When completion is attempted, the actions are applied in the order the\n"
				"uppercase-letter options are listed above. If multiple options are supplied,\n"
				"the -D option takes precedence over -E, and both take precedence over -I.\n"
				"\n"
				"Exit Status:\n"
				"Returns success unless an invalid option is supplied or an error occurs.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version_complete() {
			char *msg =
				"complete 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Help / Version (compopt)"

	#pragma region "Help"

		int bt_compopt_help(int format, int no_print) {
			char *name = "compopt";
			char *syntax = "compopt [-o|+o option] [-DEI] [name ...]";
			char *description = "Modify or display completion options.";
			char *msg =
				"\n"
				"Modify the completion options for each NAME, or, if no NAMEs are supplied,\n"
				"the completion currently being executed.  If no OPTIONs are given, print\n"
				"the completion options for each NAME or the current completion specification.\n"
				"\n"
				"Options:\n"
				"\t-o option\tSet completion option OPTION for each NAME\n"
				"\t-D\t\tChange options for the \"default\" command completion\n"
				"\t-E\t\tChange options for the \"empty\" command completion\n"
				"\t-I\t\tChange options for completion on the initial word\n"
				"\n"
				"Using `+o' instead of `-o' turns off the specified option.\n"
				"\n"
				"Arguments:\n"
				"\n"
				"Each NAME refers to a command for which a completion specification must\n"
				"have previously been defined using the `complete' builtin.  If no NAMEs\n"
				"are supplied, compopt must be called by a function currently generating\n"
				"completions, and the options for that currently-executing completion\n"
				"generator are modified.\n"
				"\n"
				"Exit Status:\n"
				"Returns success unless an invalid option is supplied or NAME does not\n"
				"have a completion specification defined.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version_compopt() {
			char *msg =
				"compopt 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Common"

	// -D, -E e -I sustituyen a los nombres, y se toma solo uno: -D antes que -E, y los dos antes
	// que -I, como en bash. Devuelve el nombre especial, o NULL si no hay ninguno
	static const char *special_name(t_parse_result *result) {
		if (has_option(result, 'D', 0)) return (COMPSPEC_DEFAULT);
		if (has_option(result, 'E', 0)) return (COMPSPEC_EMPTY);
		if (has_option(result, 'I', 0)) return (COMPSPEC_INITIAL);

		return (NULL);
	}

	// Lo ya escrito sale antes del aviso, como en bash
	static int no_specification(const char *builtin, const char *name) {
		fflush(stdout);
		error_print("%s: %s: no completion specification", builtin, name);
		return (1);
	}

	// Escribe una línea y la libera
	static void print_line(char *line) {
		if (line) printf("%s", line);
		free(line);
	}

#pragma endregion

#pragma region "Complete"

	#pragma region "Print"

		// complete -p: los nombres, o todas en el orden de bash
		static int complete_print(int argc, char **argv, const char *special) {
			int status = 0;

			if (special) {
				t_compspec *spec = compspec_find(special);
				if (!spec) return (no_specification("complete", special));
				print_line(compspec_print(special, spec));
			}
			else if (!argc) {
				size_t		count = 0;
				const char	**names = compspec_names(&count);
				for (size_t i = 0; i < count; ++i) print_line(compspec_print(names[i], compspec_find(names[i])));
				free(names);
			}
			for (int i = 0; !special && i < argc; ++i) {
				t_compspec *spec = compspec_find(argv[i]);
				if (!spec)	status = no_specification("complete", argv[i]);
				else		print_line(compspec_print(argv[i], spec));
			}

			int written = builtin_write_check("complete", 0);
			return ((status) ? status : written);
		}

	#pragma endregion

	#pragma region "Remove"

		// complete -r: los nombres, o todas
		static int complete_remove(int argc, char **argv, const char *special) {
			int status = 0;

			if (special) return ((compspec_remove(special)) ? no_specification("complete", special) : 0);
			if (!argc) {
				compspec_clear();
				return (0);
			}
			for (int i = 0; i < argc; ++i) {
				if (compspec_remove(argv[i])) status = no_specification("complete", argv[i]);
			}

			return (status);
		}

	#pragma endregion

	#pragma region "Complete"

		// Como complete_builtin de bash
		int bt_complete(int argc, char **argv) {
			t_long_option long_opts[] = {
				{"help",	NO_ARGUMENT, 0},
				{"version",	NO_ARGUMENT, 0},
				{NULL, 0, 0}
			};

			t_parse_result *result = parse_options(argc, argv, "abcdefgjksuvprDEIo:A:G:W:F:C:X:P:S:", NULL, long_opts, "complete [-abcdefgjksuv] [-pr] [-DEI] [-o option] [-A action] [-G globpat] [-W wordlist] [-F function] [-C command] [-X filterpat] [-P prefix] [-S suffix] [name ...]", IGNORE_OFF);
			if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

			if (find_long_option(result, "help"))		return (free_options(result), bt_complete_help(HELP_NORMAL, 0));
			if (find_long_option(result, "version"))	return (free_options(result), version_complete());

			t_compspec spec = {0};
			for (t_opt_value *option = result->options; option; option = option->next) {
				if (option->is_long || strchr("prDEI", option->opt)) continue;
				if (compspec_parse_flag(&spec, option->opt, option->value, "complete")) {
					compspec_free(&spec);
					return (free_options(result), 2);
				}
			}

			const char	*special = special_name(result);
			int			status = 0;

			// Sin opciones, o con -p, se listan; con -r se borran
			if (!result->options || has_option(result, 'p', 0))	status = complete_print(result->argc, result->argv, special);
			else if (has_option(result, 'r', 0))				status = complete_remove(result->argc, result->argv, special);
			else if (!special && !result->argc) {
				dprintf(STDERR_FILENO, "complete: usage: %s\n", "complete [-abcdefgjksuv] [-pr] [-DEI] [-o option] [-A action] [-G globpat] [-W wordlist] [-F function] [-C command] [-X filterpat] [-P prefix] [-S suffix] [name ...]");
				status = 2;
			}
			else if (special)	status = compspec_set(special, &spec);
			else {
				for (int i = 0; i < result->argc; ++i) {
					if (compspec_set(result->argv[i], &spec)) status = 1;
				}
			}

			compspec_free(&spec);
			free_options(result);
			return (status);
		}

	#pragma endregion

#pragma endregion

#pragma region "Compopt"

	// Como compopt_builtin de bash: -o pone y +o quita opciones de las especificaciones de los
	// nombres o, sin nombres, de la que se está usando al completar. Sin opciones, las escribe
	int bt_compopt(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "o:DEI", "o:", long_opts, "compopt [-o|+o option] [-DEI] [name ...]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_compopt_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version_compopt());

		unsigned int set = 0, unset = 0;
		for (t_opt_value *option = result->options; option; option = option->next) {
			unsigned int bit = 0;
			if (option->is_long || option->opt != 'o') continue;
			if (compspec_option(option->value, &bit)) {
				error_print("compopt: %s: invalid option name", option->value);
				return (free_options(result), 2);
			}
			if (option->is_plus)	unset |= bit;
			else					set |= bit;
		}
		int changes = (set || unset);

		const char	*special = special_name(result);
		int			status = 0;

		// Sin nombres, la especificación que se está usando
		if (!special && !result->argc) {
			unsigned int *current = compspec_current_options();
			if (!current) {
				error_print("compopt: not currently executing completion function");
				return (free_options(result), 1);
			}
			*current = (*current | set) & ~unset;
			if (!changes) print_line(compspec_print_options(NULL, *current));
			return (free_options(result), 0);
		}

		int count = (special) ? 1 : result->argc;
		for (int i = 0; i < count; ++i) {
			const char *name = (special) ? special : result->argv[i];
			t_compspec *spec = compspec_find(name);
			if (!spec) {
				status = no_specification("compopt", name);
				continue;
			}
			spec->options = (spec->options | set) & ~unset;
			if (!changes) print_line(compspec_print_options(name, spec->options));
		}

		free_options(result);
		if (!changes) {
			int written = builtin_write_check("compopt", 0);
			if (!status) status = written;
		}
		return (status);
	}

#pragma endregion
