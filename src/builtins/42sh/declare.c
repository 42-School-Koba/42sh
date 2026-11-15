#pragma region "Includes"

	#include "expansion/expansion.h"
	#include "internal/shell.h"
	#include "executor/executor.h"
	#include "executor/function.h"
	#include "executor/assign.h"
	#include "utils/utils.h"
	#include "utils/getopt.h"

#pragma endregion

#pragma region "Help / Version"

	#pragma region "Typeset"

		#pragma region "Help"

			int bt_typeset_help(int format, int no_print) {
				char *name = "typeset";
				char *syntax = "typeset [-aAfFgiIlnrtux] name[=value] ... or typeset -p [-aAfFilnrtux] [name ...]";
				char *description = "Set variable values and attributes.";
				char *msg = "    A synonym for `declare'.  See `help declare'.\n";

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

			static int version_typeset() {
				char *msg =
					"typeset 1.0.\n"
					"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
					"This is free software: you are free to change and redistribute it.\n"
					"There is NO WARRANTY, to the extent permitted by law.\n\n"

					"Written by "DEVELOPER" ("LOGIN42").\n";

				print(STDOUT_FILENO, msg, P_RESET_PRINT);

				return (0);
			}

		#pragma endregion

	#pragma endregion

	#pragma region "Declare"

		#pragma region "Help"

			int bt_declare_help(int format, int no_print) {
				char *name = "declare";
				char *syntax = "declare [-aAfFgiIlnrtux] [name[=value] ...] or declare -p [-aAfFilnrtux] [name ...]";
				char *description = "Set variable values and attributes.";
				char *msg =
					"    Declare variables and give them attributes.  If no NAMEs are given,\n"
					"    display the attributes and values of all variables.\n\n"

					"    Options:\n"
					"      -f        restrict action or display to function names and definitions\n"
					"      -F        restrict display to function names only (plus line number and\n"
					"                source file when debugging)\n"
					"      -g        create global variables when used in a shell function; otherwise\n"
					"                ignored\n"
					"      -I        if creating a local variable, inherit the attributes and value\n"
					"                of a variable with the same name at a previous scope\n"
					"      -p        display the attributes and value of each NAME\n\n"

					"    Options which set attributes:\n"
					"      -a        to make NAMEs indexed arrays (if supported)\n"
					"      -A        to make NAMEs associative arrays (if supported)\n"
					"      -i        to make NAMEs have the `integer' attribute\n"
					"      -l        to convert the value of each NAME to lower case on assignment\n"
					"      -n        make NAME a reference to the variable named by its value\n"
					"      -r        to make NAMEs readonly\n"
					"      -t        to make NAMEs have the `trace' attribute\n"
					"      -u        to convert the value of each NAME to upper case on assignment\n"
					"      -x        to make NAMEs export\n\n"

					"    Using `+' instead of `-' turns off the given attribute.\n\n"

					"    Variables with the integer attribute have arithmetic evaluation (see\n"
					"    the `let' command) performed when the variable is assigned a value.\n\n"

					"    When used in a function, `declare' makes NAMEs local, as with the `local'\n"
					"    command.  The `-g' option suppresses this behavior.\n\n"

					"    Exit Status:\n"
					"      Returns success unless an invalid option is supplied or a variable\n"
					"      assignment error occurs.\n";

				if (!no_print) print(STDOUT_FILENO, NULL, P_RESET);

				if (format == HELP_SYNTAX) {
					print(STDOUT_FILENO, ft_strjoin(name, ": ", 0),   P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(syntax, "\n", 0), P_FREE_JOIN);
				}

				if (format == HELP_DESCRIPTION) {
					print(STDOUT_FILENO, ft_strjoin(name, " - ", 0),       P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(description, "\n", 0), P_FREE_JOIN);
				}

				if (format == HELP_NORMAL) {
					print(STDOUT_FILENO, ft_strjoin(name, ": ", 0),                      P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(syntax, "\n", 0),                    P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", 0), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(msg, "\n", 0),                       P_FREE_JOIN);
				}

				if (format == HELP_MANPAGE) {
					print(STDOUT_FILENO, "NAME\n",                                       P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", name, " - ", 0),         P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(description, "\n\n", 0),             P_FREE_JOIN);
					print(STDOUT_FILENO, "SYNOPSYS\n",                                   P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", syntax, "\n\n", 0),      P_FREE_JOIN);
					print(STDOUT_FILENO, "DESCRIPTION\n",                                P_JOIN);
					print(STDOUT_FILENO, ft_strjoin_sep("    ", description, "\n\n", 0), P_FREE_JOIN);
					print(STDOUT_FILENO, ft_strjoin(msg, "\n\n", 0),                     P_FREE_JOIN);
					print(STDOUT_FILENO, "SEE ALSO\n    42sh(1)\n\n",                    P_JOIN);
				}

				if (!no_print) print(STDOUT_FILENO, NULL, P_PRINT);

				return (0);
			}

		#pragma endregion

		#pragma region "Version"

			static int version() {
				char *msg =
					"declare 1.0.\n"
					"Copyright (C) 2026 Kobayashi Corp ⓒ.\n"
					"This is free software: you are free to change and redistribute it.\n"
					"There is NO WARRANTY, to the extent permitted by law.\n\n"

					"Written by "DEVELOPER" ("LOGIN42").\n";

				print(STDOUT_FILENO, msg, P_RESET_PRINT);

				return (0);
			}

		#pragma endregion

	#pragma endregion

#pragma endregion

#pragma region "Attributes"

	// Las opciones de atributo, en el orden en que bash las escribe
	static const char	*g_letters = "aAinrtxclu";
	static const int	g_flags[] = {VAR_ARRAY, VAR_ASSOCIATIVE, VAR_INTEGER, VAR_REFERENCE, VAR_READONLY, VAR_TRACE, VAR_EXPORTED, VAR_CAPITAL, VAR_LOWER, VAR_UPPER};

	static int attributes(t_parse_result *result, int plus) {
		int flags = 0;

		for (int i = 0; g_letters[i]; ++i)
			if (has_option(result, g_letters[i], plus)) flags |= g_flags[i];
		return (flags);
	}

#pragma endregion

#pragma region "Print"

	// La variable con ese nombre en el entorno actual, sin buscar en los de fuera
	static t_var *find_here(const char *name) {
		for (int i = 0; i < HASH_SIZE; ++i)
			for (t_var *var = shell.env->variable[i]; var; var = var->next)
				if (!strcmp(var->key, name)) return (var);
		return (NULL);
	}

	// declare -p: sin nombres, todas las variables con los atributos pedidos; con nombres, cada una,
	// y la que no existe avisa y devuelve 1
	int declare_print(t_parse_result *result, const char *builtin, int local) {
		int filter = attributes(result, 0);

		if (!result->argc) {
			variable_print(shell.env, filter, SORT_NORMAL, local, 1);
			return (0);
		}

		int ret = 0;
		print(STDOUT_FILENO, NULL, P_RESET);
		for (int i = 0; i < result->argc; ++i) {
			const char	*name = result->argv[i];
			t_var		*var = NULL;

			if (local)							var = find_here(name);
			else if (!variable_validate(name))	var = variable_get(shell.env, name, 0);
			char *text = (local) ? NULL : function_stack_declaration(name);
			if (!text) text = variable_declaration(var);
			if (!text) {
				print(STDOUT_FILENO, NULL, P_PRINT);
				print(STDOUT_FILENO, NULL, P_RESET);
				error_print("%s: %s: not found", builtin, name);
				ret = 1;
				continue;
			}
			print(STDOUT_FILENO, text, P_FREE_JOIN);
			print(STDOUT_FILENO, "\n", P_JOIN);
		}
		print(STDOUT_FILENO, NULL, P_PRINT);
		return (ret);
	}

#pragma endregion

#pragma region "Name"

	#pragma region "Parse"

		// El nombre de nombre, nombre=valor, nombre+=valor o nombre[i]=valor. Devuelve NULL si
		// no es un identificador válido
		static char *declare_name_of(const char *arg, int *has_value) {
			size_t len = 0;

			while (arg[len] && arg[len] != '=' && arg[len] != '[' && !(arg[len] == '+' && arg[len + 1] == '=')) len++;
			char *name = ft_strndup(arg, len);
			if (!name) return (NULL);
			if (!len || variable_validate(name)) return (free(name), NULL);

			*has_value = (strchr(arg + len, '=') != NULL);
			if (arg[len] == '[' && !strchr(arg + len, ']')) return (free(name), NULL);
			return (name);
		}

	#pragma endregion

	#pragma region "Error"

		static int declare_error(const char *builtin, const char *name, const char *message) {
			error_print("%s: %s: %s", builtin, name, message);
			return (1);
		}

	#pragma endregion

	#pragma region "Create"

		// Crea la variable sin valor si no existe donde toca: en el entorno de la función con local,
		// heredando la exportación de la que tapa, o en el global. Una de solo lectura no se tapa
		static int declare_create(const char *name, const char *builtin, int local) {
			t_var *visible = variable_get(shell.env, name, 0);
			shell.error = 0;

			if (local && find_here(name)) return (0);
			if (!local && visible) return (0);
			if (local && visible && (visible->flags & VAR_READONLY)) return (declare_error(builtin, name, "readonly variable"));

			int type = VAR_NONE;
			if (local && visible && (visible->flags & VAR_EXPORTED)) type = VAR_EXPORTED;
			if (variable_scalar_set(shell.env, name, NULL, 0, type, local)) return (declare_error(builtin, name, "cannot assign"));
			return (0);
		}

	#pragma endregion

	#pragma region "Reference"

		// declare -n nombre=destino: el valor es el nombre al que apunta, sin seguir la referencia
		static int declare_reference(const char *name, const char *arg, int has_value, const char *builtin) {
			t_var *var = variable_get(shell.env, name, 0);
			shell.error = 0;
			if (!var) return (1);

			if (has_value) {
				const char *target = strchr(arg, '=') + 1;
				// Un nombre o un elemento de un array (a[1]), como en bash
				char *base = NULL, *subscript = NULL;
				int element = variable_array_reference(target, &base, &subscript);
				free(base);
				free(subscript);
				if ((variable_validate(target) && !element) || !strcmp(target, name)) {
					error_print("%s: `%s': invalid variable name for name reference", builtin, target);
					return (1);
				}
				// Con -l, -u o -c en la misma orden, el nombre también cambia (declare -nu r=ab)
				char operator = 0;
				if (var->flags & VAR_LOWER)		operator = 'L';
				if (var->flags & VAR_UPPER)		operator = 'U';
				if (var->flags & VAR_CAPITAL)	operator = 'C';
				char *copy = (operator) ? transform_case(target, operator) : ft_strdup(target);
				if (!copy) return (1);
				free(var->data.scalar);
				var->data.scalar = copy;
			}
			var->flags |= VAR_REFERENCE;
			return (0);
		}

	#pragma endregion

	#pragma region "Flags"

		// Pone y quita los atributos que no son de tipo. -c, -l y -u se excluyen, como en bash:
		// cada una quita las otras, así que pedir dos no deja ninguna
		static int declare_flags(t_var *var, const char *name, int set, int unset, const char *builtin) {
			const int simple = VAR_INTEGER | VAR_TRACE | VAR_EXPORTED;
			const int casing = VAR_LOWER | VAR_UPPER | VAR_CAPITAL;
			const int wanted = set & casing;

			if ((unset & VAR_READONLY) && (var->flags & VAR_READONLY)) return (declare_error(builtin, name, "readonly variable"));
			if (unset & (VAR_ARRAY | VAR_ASSOCIATIVE)) return (declare_error(builtin, name, "cannot destroy array variables in this way"));

			if (wanted) var->flags &= ~casing;
			if (wanted && !(wanted & (wanted - 1))) var->flags |= wanted;
			var->flags |= (set & simple);
			var->flags &= ~(unset & (simple | casing | VAR_REFERENCE));
			return (0);
		}

	#pragma endregion

	#pragma region "Follow"

		// Una referencia que ya apunta a algo, en una orden sin -n ni +n: los atributos y el valor
		// van al destino, como en bash (declare -n r=g; declare -x r exporta g). Devuelve el
		// argumento con el nombre del destino, o NULL si no hay que seguirla. Con un elemento
		// (r=a[1]) van al array, y array dice si hay que convertirlo: si no es un asociativo
		static char *declare_follow(const char *arg, const char *name, int local, int *array) {
			t_var *var = (local) ? find_here(name) : variable_get(shell.env, name, 0);
			shell.error = 0;
			*array = 0;
			if (!var || !(var->flags & VAR_REFERENCE) || !var->data.scalar) return (NULL);

			char *target = variable_reference_target(shell.env, name);
			if (!target) return (NULL);
			char *bracket = strchr(target, '[');
			if (bracket) {
				*bracket = '\0';
				t_var *base = variable_get(shell.env, target, 0);
				shell.error = 0;
				*array = (!base || !(base->flags & VAR_ASSOCIATIVE));
				*bracket = '[';
			}
			return (ft_strjoin(target, arg + strlen(name), J_FREE_VAL_1));
		}

	#pragma endregion

	#pragma region "Declare"

		// Un nombre: se crea si hace falta, cambia de tipo con -a y -A, toma los atributos, se
		// asigna y, al final, queda de solo lectura con -r, como en bash
		int declare_name(const char *arg, int set, int unset, int local, const char *builtin) {
			// local -: las opciones de set se restauran al volver de la función
			if (!strcmp(arg, "-") && !strcmp(builtin, "local")) return (function_save_options());

			int		has_value = 0;
			char	*name = declare_name_of(arg, &has_value);

			if (!name) {
				error_print("%s: `%s': not a valid identifier", builtin, arg);
				return (1);
			}

			int		array = 0;
			char	*followed = NULL;
			if (!((set | unset) & VAR_REFERENCE)) followed = declare_follow(arg, name, local, &array);
			if (followed) {
				free(name);
				name = declare_name_of(followed, &has_value);
				if (!name) return (free(followed), 1);
				arg = followed;
				local = 0;
				if (array) set |= VAR_ARRAY;
			}

			// -n con -a o -A no hace una referencia, como en bash: la referencia no se sigue y el
			// nombre queda como array (declare -an r=x es r=([0]="x")); si ya era una referencia,
			// deja de serlo y su valor pasa a ser el elemento 0
			int as_array = (set & VAR_REFERENCE) && (set & (VAR_ARRAY | VAR_ASSOCIATIVE));
			if (as_array) set &= ~VAR_REFERENCE;

			int failed = declare_create(name, builtin, local);
			if (!failed && as_array) {
				t_var *own = variable_get(shell.env, name, 0);
				shell.error = 0;
				if (own) own->flags &= ~VAR_REFERENCE;
			}
			if (!failed && (set & (VAR_ARRAY | VAR_ASSOCIATIVE))) {
				failed = variable_array_convert(shell.env, name, (set & VAR_ASSOCIATIVE) != 0);
				if (failed && (set & VAR_ASSOCIATIVE))	declare_error(builtin, name, "cannot convert indexed to associative array");
				else if (failed)						declare_error(builtin, name, "cannot convert associative to indexed array");
			}

			t_var *var = variable_get(shell.env, name, 0);
			shell.error = 0;
			if (!failed && !var) failed = 1;
			if (!failed && (set & VAR_REFERENCE)) {
				// Un array no puede ser una referencia: su tabla no es un nombre. Sin tocar nada,
				// tampoco los demás atributos, como en bash
				if (var->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) failed = declare_error(builtin, name, "reference variable cannot be an array");
				// Con -n, los demás atributos van a la referencia, salvo -i, como en bash
				if (!failed) failed = declare_flags(var, name, set & ~VAR_INTEGER, unset, builtin);
				if (!failed) failed = declare_reference(name, arg, has_value, builtin);
			}
			else if (!failed) {
				failed = declare_flags(var, name, set, unset, builtin);
				if (!failed && has_value) failed = (assign_text(arg, builtin, 0, local, 1) != 0);
			}

			var = variable_get(shell.env, name, 0);
			if (!failed && var && (set & VAR_READONLY)) var->flags |= VAR_READONLY;
			shell.error = 0;
			free(name);
			free(followed);
			return (failed);
		}

		// Un nombre de readonly o export, como set_or_show_attributes de bash. Con valor y con -a
		// o -A es declare -g de ese tipo; con valor y sin tipo, una asignación. Después el
		// atributo se pone aunque la asignación haya fallado (readonly -a m=x sobre un asociativo
		// lo deja -Ar). Sin valor, -a y -A no cambian el tipo. undo (-n) quita el atributo y no
		// crea la variable
		int declare_attribute(const char *arg, int attribute, int undo, int type, const char *builtin) {
			int		has_value = 0;
			char	*name = declare_name_of(arg, &has_value);

			if (!name) {
				error_print("%s: `%s': not a valid identifier", builtin, arg);
				return (1);
			}

			int		array = 0;
			char	*followed = declare_follow(arg, name, 0, &array);
			if (followed) {
				free(name);
				name = declare_name_of(followed, &has_value);
				if (!name) return (free(followed), 1);
				arg = followed;
			}

			int failed = 0;
			if (has_value) failed = declare_name(arg, type, 0, 0, builtin);
			if (!shell.discard) {
				if (!undo && !has_value) failed = declare_create(name, builtin, 0);
				if (!undo && !failed && array) failed = variable_array_convert(shell.env, name, 0);
				t_var *var = variable_get(shell.env, name, 0);
				shell.error = 0;
				if (var && undo)	var->flags &= ~attribute;
				else if (var)		var->flags |= attribute;
			}
			free(name);
			free(followed);
			return (failed);
		}

		// Los nombres de declare, typeset y local. local: las variables van al entorno actual
		int declare_names(t_parse_result *result, const char *builtin, int local) {
			int set = attributes(result, 0);
			int unset = attributes(result, 1);
			int ret = 0;

			// Un error que descarta la orden (declare -i x=1/0) para también el resto de nombres
			for (int i = 0; i < result->argc && !shell.discard; ++i)
				if (declare_name(result->argv[i], set, unset, local, builtin)) ret = 1;
			if (ret && (shell.exit || shell.discard)) return (arith_status());
			return (ret);
		}

	#pragma endregion

#pragma endregion

#pragma region "Compound"

	// Las órdenes de declaración
	int declare_is_declaration(const char *name) {
		if (!name) return (0);
		return (!strcmp(name, "declare") || !strcmp(name, "typeset") || !strcmp(name, "local")
			|| !strcmp(name, "export") || !strcmp(name, "readonly"));
	}

	// nombre=(...) en una orden de declaración con -a o -A: antes de expandir la lista, bash
	// declara la variable con ese tipo (expand_declaration_argument) y, si no puede, descarta la
	// orden. El aviso sale sin el nombre del builtin o, si la variable no es de la función que se
	// ejecuta, con el de la función. Con declare, typeset y local en una función el error no
	// descarta: el builtin avisa otra vez y sigue. Devuelve 1 si hay que descartar la orden
	int declare_compound_check(const char *command, const char *text, int associative, int global) {
		size_t len = 0;
		while (text[len] && text[len] != '=' && !(text[len] == '+' && text[len + 1] == '=')) len++;
		char *name = ft_strndup(text, len);
		if (!name) return (0);
		if (variable_validate(name)) return (free(name), 0);

		const int function = (shell.env->sourced == SRC_FUNCTION);
		const int forcelocal = (function && strcmp(command, "export") && strcmp(command, "readonly"));
		t_var *here = find_here(name);
		t_var *var = here;
		if (!forcelocal || global) var = variable_get(shell.env, name, 0);
		shell.error = 0;

		const char *message = NULL;
		if (var && associative && (var->flags & VAR_ARRAY))			message = "cannot convert indexed to associative array";
		else if (var && !associative && (var->flags & VAR_ASSOCIATIVE))	message = "cannot convert associative to indexed array";
		if (!message) return (free(name), 0);

		// El prefijo es la orden que ejecuta el texto, como el this_command_name de bash: eval,
		// . o la función, salvo con la variable local de la función
		const char *running = NULL;
		if (shell.eval_depth && shell.eval_call == shell.call)	running = "eval";
		else if (shell.call && !shell.call->function)			running = shell.call->command;
		else if (shell.call && !here)							running = shell.call->function->name;
		if (running)	error_print("%s: %s: %s", running, name, message);
		else			error_print("%s: %s", name, message);
		free(name);
		return (!forcelocal);
	}

#pragma endregion

#pragma region "Functions"

	// Como declare_internal de bash con -f o -F. Sin nombres, lista las funciones (enteras, o con
	// -F solo la línea de declare), filtradas por -r y -x. Con nombres: -p escribe como el listado,
	// -r, -x, +r y +x cambian los atributos, y si no, se escribe solo la definición o, con -F, el nombre.
	// Un nombre que no existe devuelve 1 sin avisar
	static int declare_functions(t_parse_result *result) {
		int names_only		= has_option(result, 'F', 0);
		int print_mode		= has_option(result, 'p', 0);
		int set_readonly	= has_option(result, 'r', 0);
		int set_export		= has_option(result, 'x', 0);
		int unset_readonly	= has_option(result, 'r', 1);
		int unset_export	= has_option(result, 'x', 1);

		if (!result->argc) {
			int count = 0;
			t_function **functions = functions_sorted(&count);
			for (int i = 0; i < count; ++i) {
				if (set_readonly && !functions[i]->readonly) continue;
				if (set_export && !functions[i]->exported) continue;
				function_print(functions[i], !names_only);
			}
			free(functions);
			return (0);
		}

		int ret = 0;
		for (int i = 0; i < result->argc; ++i) {
			t_function *function = function_find(result->argv[i]);
			if (!function) {
				ret = 1;
				continue;
			}

			if (function->readonly && unset_readonly) {
				error_print("declare: %s: readonly function", function->name);
				ret = 1;
			} else if (print_mode)			function_print(function, !names_only);
			else if (set_readonly || set_export || unset_readonly || unset_export) {
				if (set_readonly)	function->readonly = 1;
				if (set_export)		function->exported = 1;
				if (unset_export)	function->exported = 0;
			} else if (names_only)			printf("%s\n", function->name);
			else {
				char *text = function_text(function->name, function->body);
				printf("%s\n", (text) ? text : "");
				free(text);
			}
		}
		return (ret);
	}

#pragma endregion

#pragma region "Declare"

	int bt_declare(int argc, char **argv) {
		t_long_option long_opts[] = {
			{"help",	NO_ARGUMENT, 0},
			{"version",	NO_ARGUMENT, 0},
			{NULL, 0, 0}
		};

		char *syntax = "declare [-aAfFgiIlnrtux] [name[=value] ...] or declare -p [-aAfFilnrtux] [name ...]";
		if (argc && !strcmp(argv[0], "typeset")) syntax = "typeset [-aAfFgiIlnrtux] name[=value] ... or typeset -p [-aAfFilnrtux] [name ...]";

		t_parse_result *result = parse_options(argc, argv, "fFgIpaAcilnrtux", "aAcilnrtux", long_opts, syntax, IGNORE_OFF);
		if (!result) return (free_options(result), (shell.error == E_OPT_MAX || shell.error == E_OPT_INVALID || shell.error == E_OPT_NO_ARGUMENT) ? 2 : 1);

		if (find_long_option(result, "help") && !strcmp(argv[0], "typeset"))	return (free_options(result), bt_typeset_help(HELP_NORMAL, 0));
		if (find_long_option(result, "help"))									return (free_options(result), bt_declare_help(HELP_NORMAL, 0));
		if (find_long_option(result, "version") && !strcmp(argv[0], "typeset"))	return (free_options(result), version_typeset());
		if (find_long_option(result, "version"))								return (free_options(result), version());

		// Como bash, un fallo al escribir el listado de funciones se avisa pero no cuenta
		if (has_option(result, 'f', 0) || has_option(result, 'F', 0)) {
			int ret = declare_functions(result);
			if (result->argc)	ret = builtin_write_check(argv[0], ret);
			else				builtin_write_check(argv[0], ret);
			return (free_options(result), ret);
		}

		// En una función las variables son locales, salvo con -g
		int local = (shell.env->sourced == SRC_FUNCTION && !has_option(result, 'g', 0));
		int ret = 0;

		if (has_option(result, 'p', 0))				ret = builtin_write_check(argv[0], declare_print(result, argv[0], 0));
		else if (!result->argc && (attributes(result, 0) || attributes(result, 1)))	ret = builtin_write_check(argv[0], declare_print(result, argv[0], 0));
		else if (!result->argc) {
			variable_print(shell.env, VAR_NONE, SORT_NORMAL, 0, 0);
			int count = 0;
			t_function **functions = functions_sorted(&count);
			// Sin opciones, como bash, solo las definiciones, sin los atributos
			for (int i = 0; i < count; ++i) {
				char *text = function_text(functions[i]->name, functions[i]->body);
				printf("%s\n", (text) ? text : "");
				free(text);
			}
			free(functions);
			ret = builtin_write_check(argv[0], 0);
		}
		else ret = declare_names(result, argv[0], local);

		return (free_options(result), ret);
	}

#pragma endregion
