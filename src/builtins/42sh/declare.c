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
				char *msg =
					"\n"
					"A synonym for `declare'.  See `help declare'.\n";

				return (builtin_help(format, no_print, name, syntax, description, msg));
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
					"\n"
					"Declare variables and give them attributes.  If no NAMEs are given,\n"
					"display the attributes and values of all variables.\n"
					"\n"
					"Options:\n"
					"  -f\trestrict action or display to function names and definitions\n"
					"  -F\trestrict display to function names only (plus line number and\n"
					"\t\tsource file when debugging)\n"
					"  -g\tcreate global variables when used in a shell function; otherwise\n"
					"\t\tignored\n"
					"  -I\tif creating a local variable, inherit the attributes and value\n"
					"\t\tof a variable with the same name at a previous scope\n"
					"  -p\tdisplay the attributes and value of each NAME\n"
					"\n"
					"Options which set attributes:\n"
					"  -a\tto make NAMEs indexed arrays (if supported)\n"
					"  -A\tto make NAMEs associative arrays (if supported)\n"
					"  -i\tto make NAMEs have the `integer' attribute\n"
					"  -l\tto convert the value of each NAME to lower case on assignment\n"
					"  -n\tmake NAME a reference to the variable named by its value\n"
					"  -r\tto make NAMEs readonly\n"
					"  -t\tto make NAMEs have the `trace' attribute\n"
					"  -u\tto convert the value of each NAME to upper case on assignment\n"
					"  -x\tto make NAMEs export\n"
					"\n"
					"Using `+' instead of `-' turns off the given attribute.\n"
					"\n"
					"Variables with the integer attribute have arithmetic evaluation (see\n"
					"the `let' command) performed when the variable is assigned a value.\n"
					"\n"
					"When used in a function, `declare' makes NAMEs local, as with the `local'\n"
					"command.  The `-g' option suppresses this behavior.\n"
					"\n"
					"Exit Status:\n"
					"Returns success unless an invalid option is supplied or a variable\n"
					"assignment error occurs.\n";

				return (builtin_help(format, no_print, name, syntax, description, msg));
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

	// La variable con ese nombre en un entorno, sin buscar en los de fuera
	static t_var *find_in(const t_env *env, const char *name) {
		for (int i = 0; i < HASH_SIZE; ++i)
			for (t_var *var = env->variable[i]; var; var = var->next)
				if (!strcmp(var->key, name)) return (var);
		return (NULL);
	}

	// La del entorno actual
	static t_var *find_here(const char *name) {
		return (find_in(shell.env, name));
	}

	// Una de solo lectura que impide hacer local su nombre: solo la global, como en bash. La
	// local de solo lectura de otra función, no: la nueva la tapa
	static int readonly_global(const t_var *visible) {
		if (!visible || !(visible->flags & VAR_READONLY)) return (0);
		return (find_in(variable_global_env(shell.env), visible->key) == visible);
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
		// Con [ detrás del nombre: con valor tiene que ser una asignación entera (a[1]=x, no
		// a[]]=x), y sin valor acabar en el ] que cierra el índice (a[1], no a[1]x)
		static int subscript_well_formed(const char *arg, size_t len, int has_value) {
			if (arg[len] != '[') return (1);
			if (has_value) return (lex_assignment_end(arg) > 0);

			int depth = 0;
			for (size_t i = len; arg[i]; ++i) {
				if (arg[i] == '[') depth++;
				else if (arg[i] == ']' && --depth == 0) return (!arg[i + 1]);
			}
			return (0);
		}

		static char *declare_name_of(const char *arg, int *has_value) {
			size_t len = 0;

			while (arg[len] && arg[len] != '=' && arg[len] != '[' && !(arg[len] == '+' && arg[len + 1] == '=')) len++;
			char *name = ft_strndup(arg, len);
			if (!name) return (NULL);
			if (!len || variable_validate(name)) return (free(name), NULL);

			*has_value = (strchr(arg + len, '=') != NULL);
			if (!subscript_well_formed(arg, len, *has_value)) return (free(name), NULL);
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
		// Con localvar_inherit, la local nueva toma el valor y los atributos de la visible, como en
		// bash, salvo -n: de una referencia se copia el nombre al que apunta, como texto
		// declare -I o local -I: como localvar_inherit, solo para esta orden
		static int g_inherit;

		static int declare_inherit(const char *name, const t_var *visible) {
			const int	kept = VAR_EXPORTED | VAR_INTEGER | VAR_LOWER | VAR_UPPER | VAR_CAPITAL | VAR_TRACE;
			int			collection = (visible->flags & (VAR_ARRAY | VAR_ASSOCIATIVE)) && !(visible->flags & VAR_REFERENCE);
			const char	*scalar = NULL;

			if (!collection) scalar = visible->data.scalar;
			if (variable_scalar_set(shell.env, name, scalar, 0, VAR_NONE, 1)) return (1);
			if (collection) {
				t_var	**elements = NULL;
				int		count = variable_elements(visible, &elements);
				int		associative = (visible->flags & VAR_ASSOCIATIVE) != 0;
				int		failed = (count < 0 || variable_array_convert(shell.env, name, associative));

				for (int i = 0; !failed && i < count; ++i) {
					if (associative)	failed = variable_assoc_set(shell.env, name, elements[i]->key, elements[i]->data.scalar, 0, 1);
					else				failed = variable_array_set(shell.env, name, atol(elements[i]->key), elements[i]->data.scalar, 0, 1);
				}
				free(elements);
				if (failed) return (1);
			}

			t_var *own = variable_get(shell.env, name, 0);
			shell.error = 0;
			if (!own) return (1);
			own->flags |= (visible->flags & kept);
			if (collection && (visible->flags & VAR_UNASSIGNED)) own->flags |= VAR_UNASSIGNED;
			return (0);
		}

		static int declare_create(const char *name, const char *builtin, int local) {
			t_var *visible = variable_get(shell.env, name, 0);
			shell.error = 0;

			if (local && find_here(name)) return (0);
			if (!local && visible) return (0);
			if (local && readonly_global(visible)) return (declare_error(builtin, name, "readonly variable"));
			if (local && visible && (shell.options.localvar_inherit || g_inherit)) {
				if (declare_inherit(name, visible)) return (declare_error(builtin, name, "cannot assign"));
				return (0);
			}

			int type = VAR_NONE;
			if (local && visible && (visible->flags & VAR_EXPORTED)) type = VAR_EXPORTED;
			// La que tapa una asignación temporal (x=1 local x, o local x en f con x=1 f) toma su
			// valor, como make_local_variable de bash
			const char *value = NULL;
			if (local && visible && !(visible->flags & (VAR_ARRAY | VAR_ASSOCIATIVE | VAR_REFERENCE)) && temporary_visible(name)) value = visible->data.scalar;
			char *copy = (value) ? ft_strdup(value) : NULL;
			int failed = variable_scalar_set(shell.env, name, copy, 0, type, local);
			free(copy);
			if (failed) return (declare_error(builtin, name, "cannot assign"));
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

	#pragma region "Stack"

		// Atributos de una de la pila, como declare_flags; no son arrays asociativos ni referencias
		static int declare_stack(const char *name, int set, int unset, int has_value, int local, const char *builtin) {
			const int	simple = VAR_INTEGER | VAR_TRACE | VAR_EXPORTED;
			const int	casing = VAR_LOWER | VAR_UPPER | VAR_CAPITAL;
			const int	wanted = set & casing;
			int			quiet = (!strcmp(builtin, "export") || !strcmp(builtin, "readonly"));
			int			flags = function_stack_flags(name);

			if (set & VAR_REFERENCE)								return (declare_error(builtin, name, "reference variable cannot be an array"));
			if (set & VAR_ASSOCIATIVE)								return (declare_error(builtin, name, "cannot convert indexed to associative array"));
			if ((unset & VAR_READONLY) && (flags & VAR_READONLY))	return (declare_error(builtin, name, "readonly variable"));
			if (unset & VAR_ARRAY)									return (declare_error(builtin, name, "cannot destroy array variables in this way"));
			if (!quiet && (has_value || local))						return (declare_error(builtin, name, "variable may not be assigned value"));
			if (has_value && (flags & VAR_READONLY))				return (declare_error(builtin, name, "readonly variable"));

			if (wanted) function_stack_set_flags(name, 0, casing);
			if (wanted && !(wanted & (wanted - 1))) function_stack_set_flags(name, wanted, 0);
			function_stack_set_flags(name, (set & (simple | VAR_READONLY)), unset & (simple | casing));
			return (0);
		}

		// GROUPS con valor o local, como declare_stack: declare, typeset y local avisan, sin tocar
		// los atributos; export y readonly no le dan el valor, pero sí ponen el atributo
		// (declare_attribute)
		static int declare_noassign(const char *name, int has_value, int local, const char *builtin) {
			const t_var	*var = variable_get_stored(shell.env, name, 1);
			int			quiet = (!strcmp(builtin, "export") || !strcmp(builtin, "readonly"));

			shell.error = 0;
			if (!quiet && (has_value || local))						return (declare_error(builtin, name, "variable may not be assigned value"));
			if (has_value && var && (var->flags & VAR_READONLY))	return (declare_error(builtin, name, "readonly variable"));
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

			// declare a[1] sin valor hace de a un array, como en bash, salvo si ya es asociativo
			if (!has_value && strchr(arg, '[')) {
				const t_var *existing = variable_get(shell.env, name, 0);
				shell.error = 0;
				if (!existing || !(existing->flags & VAR_ASSOCIATIVE)) set |= VAR_ARRAY;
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

			// Las de la pila (FUNCNAME, BASH_SOURCE...), como en bash: declare, typeset y local
			// no pueden darles valor ni hacerlas locales, y export y readonly con valor no se lo
			// dan. Los atributos sí se quedan
			if (function_stack_variable(name)) {
				int failed = declare_stack(name, set, unset, has_value, local, builtin);
				free(name);
				free(followed);
				return (failed);
			}

			// GROUPS, lo mismo, pero es un array de verdad: sin valor, los atributos son los de
			// cualquier variable
			if (variable_noassign(shell.env, name) && (local || has_value)) {
				int failed = declare_noassign(name, has_value, local, builtin);
				free(name);
				free(followed);
				return (failed);
			}

			// -n con -a o -A no hace una referencia, como en bash: la referencia no se sigue y el
			// nombre queda como array (declare -an r=x es r=([0]="x")); si ya era una referencia,
			// deja de serlo y su valor pasa a ser el elemento 0
			int as_array = (set & VAR_REFERENCE) && (set & (VAR_ARRAY | VAR_ASSOCIATIVE));
			if (as_array) set &= ~VAR_REFERENCE;

			int failed = declare_create(name, builtin, local);
			// Una referencia sin valor (declare -n r) también deja de serlo, sin aviso
			if (!failed && (set & (VAR_ARRAY | VAR_ASSOCIATIVE))) {
				t_var *own = variable_get(shell.env, name, 0);
				shell.error = 0;
				if (own && (as_array || !own->data.scalar)) own->flags &= ~VAR_REFERENCE;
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
				if (!failed && has_value) failed = (assign_text(arg, builtin, ASSIGN_EXPAND_KEY | ASSIGN_KEY_ALWAYS, local, 1) != 0);
			}
			// x=1 declare -x x deja x en el shell, como export. En una función, la que se crea es
			// local y la temporal no cambia
			if (!failed && (set & (VAR_EXPORTED | VAR_READONLY))) temporary_propagate(name);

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
			// readonly y export no admiten un elemento, como en bash: el error lleva lo de antes del =
			if (strchr(arg, '[') && (!strchr(arg, '=') || strchr(arg, '[') < strchr(arg, '='))) {
				size_t len = strcspn(arg, "=");
				if (len && arg[len] == '=' && arg[len - 1] == '+') len--;
				error_print("%s: `%.*s': not a valid identifier", builtin, (int)len, arg);
				free(name);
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

			// Sobre las de la pila solo cambia el atributo, como en bash
			if (function_stack_variable(name)) {
				int failed = 0;
				if (has_value && (function_stack_flags(name) & VAR_READONLY)) failed = declare_error(builtin, name, "readonly variable");
				else if (undo)	function_stack_set_flags(name, 0, attribute);
				else			function_stack_set_flags(name, attribute, 0);
				free(name);
				free(followed);
				return (failed);
			}

			int failed = 0;
			if (has_value) failed = declare_name(arg, type, 0, 0, builtin);
			if (!shell.discard) {
				if (!undo && !has_value) failed = declare_create(name, builtin, 0);
				if (!undo && !failed && array) failed = variable_array_convert(shell.env, name, 0);
				// x=1 export x deja x en el shell
				if (!undo) temporary_propagate(name);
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
			g_inherit = has_option(result, 'I', 0);
			for (int i = 0; i < result->argc && !shell.discard; ++i)
				if (declare_name(result->argv[i], set, unset, local, builtin)) ret = 1;
			g_inherit = 0;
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

	// El prefijo de los avisos de declare_compound_check: la orden que ejecuta el texto, como el
	// this_command_name de bash: eval, . o la función, salvo con la variable local de la función
	static const char *compound_running(const t_var *here) {
		if (shell.eval_depth && shell.eval_call == shell.call)	return ("eval");
		if (shell.call && !shell.call->function)				return (shell.call->command);
		if (shell.call && !here)								return (shell.call->function->name);
		return (NULL);
	}

	// nombre=(...) sobre una variable de solo lectura, como expand_declaration_argument de
	// bash. Si la orden crea una local de la función (declare, typeset o local sin -g, y sin una
	// local que ya exista), la global de solo lectura avisa con el prefijo de compound_running y
	// no descarta: el builtin avisa otra vez y sigue. Si no, asigna fuera del builtin: avisa sin
	// prefijo y descarta. Las noassign (GROUPS, FUNCNAME...) no cuentan: asignarlas no hace nada
	// (docs/manual/paginas/mejoras.md) y el builtin da los avisos. Devuelve 1 si hay que descartar la orden
	static int compound_protected(const char *name, int creates_local, const t_var *here) {
		if (variable_noassign(shell.env, name)) return (0);

		const t_var *visible = variable_get(shell.env, name, 0);
		shell.error = 0;
		if (!creates_local) {
			if (visible && (visible->flags & VAR_READONLY)) error_print("%s: readonly variable", name);
			return (visible && (visible->flags & VAR_READONLY));
		}
		if (!readonly_global(visible)) return (0);

		const char *running = compound_running(here);
		if (running)	error_print("%s: %s: readonly variable", running, name);
		else			error_print("%s: readonly variable", name);
		return (0);
	}

	// nombre=(...) en una orden de declaración: antes de expandir la lista, bash declara la
	// variable (expand_declaration_argument) y, si no puede, descarta la orden. Con -a o -A
	// (typed), con ese tipo: el aviso sale sin el nombre del builtin o, si la variable no es de
	// la función que se ejecuta, con el de la función. Con declare, typeset y local en una
	// función el error no descarta: el builtin avisa otra vez y sigue. Después, las de solo
	// lectura y las noassign (compound_protected). Devuelve 1 si hay que descartar la orden
	int declare_compound_check(const char *command, const char *text, int typed, int associative, int global) {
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
		if (typed && var && associative && (var->flags & VAR_ARRAY))			message = "cannot convert indexed to associative array";
		else if (typed && var && !associative && (var->flags & VAR_ASSOCIATIVE))	message = "cannot convert associative to indexed array";
		if (!message) {
			int discard = compound_protected(name, forcelocal && !global && !here, here);
			return (free(name), discard);
		}

		const char *running = compound_running(here);
		if (running)	error_print("%s: %s: %s", running, name, message);
		else			error_print("%s: %s", name, message);
		free(name);
		return (!forcelocal);
	}

#pragma endregion

#pragma region "Functions"

	// Como declare_internal de bash con -f o -F. Sin nombres, lista las funciones (enteras, o con
	// -F solo la línea de declare), filtradas por -r y -x. Con nombres: -p escribe como el listado,
	// -r, -x, +r y +x cambian los atributos, y si no, se escribe solo la definición o, con -F, el nombre
	// (con extdebug, también la línea y el fichero donde se definió, como en bash).
	// Un nombre que no existe devuelve 1 sin avisar
	int declare_functions(t_parse_result *result, const char *builtin) {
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
			// nombre=valor no define una función, como en bash
			const char *equal = strchr(result->argv[i], '=');
			if (equal && equal != result->argv[i]) {
				char *name = ft_strndup(result->argv[i], equal - result->argv[i]);
				int assignment = !variable_validate(name);
				free(name);
				if (assignment) {
					error_print("%s: cannot use `-f' to make functions", builtin);
					ret = 1;
					continue;
				}
			}
			t_function *function = function_find(result->argv[i]);
			if (!function) {
				ret = 1;
				continue;
			}

			if (function->readonly && unset_readonly) {
				error_print("%s: %s: readonly function", builtin, function->name);
				ret = 1;
			} else if (print_mode)			function_print(function, !names_only);
			else if (set_readonly || set_export || unset_readonly || unset_export) {
				if (set_readonly)	function->readonly = 1;
				if (set_export)		function->exported = 1;
				if (unset_export)	function->exported = 0;
			} else if (names_only && shell.options.extdebug) {
				printf("%s %d %s\n", function->name, function->line, (function->source) ? function->source : "");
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
			int ret = declare_functions(result, argv[0]);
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
