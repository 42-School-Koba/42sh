#pragma region "Includes"

	#include "terminal/readinput/completion.h"
	#include "internal/cleanup.h"
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

	#include <stdio.h>

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_compgen_help(int format, int no_print) {
			char *name = "compgen";
			char *syntax = "compgen [-abcdefgjksuv] [-o option] [-A action] [-G globpat] [-W wordlist] [-F function] [-C command] [-X filterpat] [-P prefix] [-S suffix] [word]";
			char *description = "Display possible completions depending on the options.";
			char *msg =
				"\n"
				"Intended to be used from within a shell function generating possible\n"
				"completions.  If the optional WORD argument is supplied, matches against\n"
				"WORD are generated.\n"
				"\n"
				"Exit Status:\n"
				"Returns success unless an invalid option is supplied or an error occurs.\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"compgen 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Compgen"

	static void release_spec(void *data) {
		compspec_free(data);
	}

	static void release_options(void *data) {
		t_parse_result **result = data;

		free_options(*result);
		*result = NULL;
	}

	// Como compgen_builtin de bash: las opciones forman una especificación, que se genera para
	// la palabra (la primera que no es opción) y se escribe una por línea. Sin ninguna opción no
	// hace nada. Si no sale ninguna, -o bashdefault y -o default buscan como el Tab sin
	// especificación; con ninguna, devuelve 1
	int bt_compgen(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, "abcdefgjksuvo:A:G:W:F:C:X:P:S:", NULL, long_opts, "compgen [-abcdefgjksuv] [-o option] [-A action] [-G globpat] [-W wordlist] [-F function] [-C command] [-X filterpat] [-P prefix] [-S suffix] [word]", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help"))		return (free_options(result), bt_compgen_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		// Las opciones y la especificación viven mientras -W, -F y -C ejecutan órdenes
		t_compspec	spec = {0};
		t_cleanup	spec_cleanup, result_cleanup;
		cleanup_push(&result_cleanup, release_options, &result);
		cleanup_push(&spec_cleanup, release_spec, &spec);
		for (t_opt_value *option = result->options; option; option = option->next) {
			if (option->is_long) continue;
			if (compspec_parse_flag(&spec, option->opt, option->value, "compgen")) {
				cleanup_pop(&spec_cleanup);
				cleanup_pop(&result_cleanup);
				compspec_free(&spec);
				return (free_options(result), 2);
			}
		}
		if (!result->options) {
			cleanup_pop(&spec_cleanup);
			cleanup_pop(&result_cleanup);
			return (free_options(result), 0);
		}

		t_comp_line	line = {"compgen", (result->argc) ? result->argv[0] : "", "", "compgen"};
		size_t		count = 0;
		char		**names = compspec_generate(&spec, &line, &count);

		// Sin opciones generadas, la búsqueda del Tab
		if (!count && (spec.options & COPT_BASHDEFAULT)) {
			t_compspec fallback = {0};
			fallback.actions = CA_COMMAND;
			if (line.word[0] == '$')		fallback.actions = CA_VARIABLE;
			else if (line.word[0] == '~')	fallback.actions = CA_USER;
			names = compspec_generate(&fallback, &line, &count);
		}
		if (!count && (spec.options & COPT_DEFAULT)) {
			t_compspec fallback = {0};
			fallback.actions = CA_FILE;
			names = compspec_generate(&fallback, &line, &count);
		}
		cleanup_pop(&spec_cleanup);
		cleanup_pop(&result_cleanup);
		compspec_free(&spec);
		free_options(result);

		for (size_t i = 0; i < count; ++i) printf("%s\n", names[i]);
		array_free(names);
		if (!count) return (1);

		return (builtin_write_check("compgen", 0));
	}

#pragma endregion
