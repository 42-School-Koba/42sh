#pragma region "Includes"

	#include "terminal/colors.h"
	#include "internal/shell.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Help"

		int bt_banner_help(int format, int no_print) {
			char *name = "banner";
			char *syntax = "banner";
			char *description = "Display 42sh banner.";
			char *msg =
				"\n"
				"Displays the 42sh banner in ASCII art\n";

			return (builtin_help(format, no_print, name, syntax, description, msg));
		}

	#pragma endregion

	#pragma region "Version"

		static int version() {
			char *msg =
				"banner 1.0.\n"
				"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
				"This is free software: you are free to change and redistribute it.\n"
				"There is NO WARRANTY, to the extent permitted by law.\n\n"

				"Written by "DEVELOPER" ("LOGIN42").\n";

			print(STDOUT_FILENO, msg, P_RESET_PRINT);

			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Banner"

	int bt_banner(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		t_parse_result *result = parse_options(argc, argv, NULL, NULL, long_opts, "banner", IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);


		if (find_long_option(result, "help"))		return (free_options(result), bt_banner_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version"))	return (free_options(result), version());

		print(STDOUT_FILENO, RED600"\n\t        ,--,                                        \n",   P_RESET);
		print(STDOUT_FILENO, RED600  "\t      ,--.'|      ,----,  "Y"           ,---,     \n",     P_JOIN);
		print(STDOUT_FILENO, RED600  "\t   ,--,  | :    .'   .' \\"Y"          ,--.' |     \n",    P_JOIN);
		print(STDOUT_FILENO, RED600  "\t,---.'|  : '  ,----,'    |"Y"         |  |  :     \n",     P_JOIN);
		print(STDOUT_FILENO, RED600  "\t;   : |  | ;  |    :  .  ;"Y".--.--.  :  :  :     \n",     P_JOIN);
		print(STDOUT_FILENO, RED600  "\t|   | : _' |  ;    |.'  /"Y"/  /    ' :  |  |,--. \n",     P_JOIN);
		print(STDOUT_FILENO, RED600  "\t:   : |.'  |  `----'/  ;"Y"|  :  /`./ |  :  '   | \n",     P_JOIN);
		print(STDOUT_FILENO, RED600  "\t|   ' '  ; :    /  ;  / "Y"|  :  ;_   |  |   /' : \n",     P_JOIN);
		print(STDOUT_FILENO, RED600  "\t\\   \\  .'. |   ;  /  /-,"Y" \\  \\    `.'  :  | | | \n", P_JOIN);
		print(STDOUT_FILENO, RED600  "\t `---`:  | '  /  /  /.`|"Y"  `----.   \\  |  ' | : \n",    P_JOIN);
		print(STDOUT_FILENO, RED600  "\t      '  ; |./__;      :"Y" /  /`--'  /  :  :_:,' \n",     P_JOIN);
		print(STDOUT_FILENO, RED600  "\t      |  : ;|   :    .' "Y"'--'.     /|  | ,'     \n",     P_JOIN);
		print(STDOUT_FILENO, RED600  "\t      '  ,/ ;   | .'     "Y" `--'---' `--''       \n",     P_JOIN);
		print(STDOUT_FILENO, RED600  "\t      '--'  `---'                                \n\n"NC,  P_PRINT);

		return (free_options(result), 0);
	}

#pragma endregion
