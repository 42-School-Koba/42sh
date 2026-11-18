#!/usr/bin/env bash
#
# Runner de tests del parser: compara 42sh con bash caso a caso.
#
# Uso:	tests/parser/run.sh [-v] [-k] [fichero.txt | directorio...]
#		-v	muestra las diferencias de los casos que fallan
#		-k	conserva los directorios temporales de los casos que fallan
#		Un directorio ejecuta todos sus .txt. Sin argumentos, los de tests/parser/casos/.
#		tests/shell/run.sh usa este mismo runner con tests/shell/casos/.
#
# Variables:
#		SH42		binario a probar (por defecto, ./42sh en la raíz del repositorio)
#		BASH_REF	bash de referencia (por defecto, bash del PATH)
#		TIMEOUT		segundos por ejecución (por defecto, 5)
#		JOBS		casos a la vez (por defecto, los núcleos de la máquina). Cada caso
#					trabaja en su propio directorio y los resultados se escriben al final
#					en el orden de los ficheros, como con JOBS=1
#
# Formato de los ficheros de casos. Cada caso empieza con una cabecera y sigue
# con su cuerpo hasta la siguiente cabecera. Las líneas vacías del final del
# cuerpo se ignoran.
#
#		@ <tipo> [<modo>] [gen]: <descripción>
#		<cuerpo>
#
# Tipos:
#		sintaxis	Solo la validez sintáctica. Si bash -n la da por válida, 42sh no
#					puede dar errores de sintaxis y tiene que dar los mismos avisos, como
#					el de un heredoc sin delimitador. Si bash -n da error, 42sh tiene que
#					dar los mismos mensajes de error de sintaxis y salir con 2.
#		salida		Comparación completa con bash: stdout, stderr, código de salida
#					y ficheros creados en el directorio de trabajo.
#		tokens		Volcado de tokens de 42sh (SH42_DEBUG_TOKENS) comparado con el que
#					se escribe en el propio caso, detrás de una línea "@@". No usa bash.
#		ast			Igual, con el volcado del AST (SH42_DEBUG_AST). Las órdenes se ejecutan,
#					así que conviene que no escriban en stdout.
#		mejora		Algo que 42sh hace distinto de bash a propósito (docs/manual/paginas/mejoras.md). No usa
#					bash: detrás de "@@" va lo esperado, con el formato de las diferencias
#					de los casos de salida: "rc: N", "--- stdout", "--- stderr" y "--- ficheros",
#					en texto normal (se compara después de pasar los dos por cat -v).
#
# En los modos script, la validez con bash -n no ejecuta nada: un shopt -s extglob
# no tiene efecto. Esos casos tienen que ser de tipo salida.
#
# Modos:
#		c		42sh -c '<cuerpo>' (por defecto)
#		script	42sh caso.sh
#		stdin	42sh < caso.sh
#
# Con gen, el cuerpo no es la entrada sino un comando de bash que la genera
# por su salida estándar.
#
# En los mensajes de bash, el prefijo "bash: " se sustituye por "42sh: ".
# Además, cualquier informe de AddressSanitizer o UBSan, un crash o un timeout
# hacen fallar el caso.

#pragma region "Configuración"

	ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
	SH42="${SH42:-$ROOT/42sh}"
	BASH_REF="${BASH_REF:-bash}"
	TIMEOUT="${TIMEOUT:-5}"
	JOBS="${JOBS:-$(nproc 2>/dev/null || echo 4)}"
	VERBOSE=0
	KEEP=0

	while getopts "vk" opt; do
		case "$opt" in
			v) VERBOSE=1 ;;
			k) KEEP=1 ;;
			*) echo "uso: $0 [-v] [-k] [fichero.txt...]" >&2; exit 2 ;;
		esac
	done
	shift $((OPTIND - 1))

	SH42="$(realpath "$SH42" 2>/dev/null)"
	if [[ ! -x "$SH42" ]]; then
		echo "run.sh: no se encuentra el binario de 42sh; compila con make o define SH42" >&2
		exit 2
	fi

	if (($# == 0)); then
		set -- "$ROOT"/tests/parser/casos
	fi
	files=()
	for arg in "$@"; do
		if [[ -d "$arg" ]]; then files+=("$arg"/*.txt); else files+=("$arg"); fi
	done
	set -- "${files[@]}"

	if [[ -t 1 ]]; then
		C_OK=$'\e[32m' C_FAIL=$'\e[31m' C_DIM=$'\e[2m' C_NC=$'\e[0m'
	else
		C_OK='' C_FAIL='' C_DIM='' C_NC=''
	fi

	ref_version="$("$BASH_REF" -c 'echo "${BASH_VERSINFO[0]}.${BASH_VERSINFO[1]}"')"
	if [[ "$ref_version" != "5.2" ]]; then
		echo "${C_DIM}aviso: la referencia es bash 5.2 y se está usando bash $ref_version${C_NC}" >&2
	fi

	TMP_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/42sh-tests.XXXXXX")"
	trap 'rm -rf "$TMP_ROOT"' EXIT

	passed=0
	failed=0

#pragma endregion

#pragma region "Ejecución"

	# run_shell <dir> <modo> <tipo_ejecución> <shell...>
	# Ejecuta el caso dentro de <dir> y deja stdout, stderr y rc en <dir>/.out, .err y .rc.
	# <tipo_ejecución> es "run" para ejecutar o "check" para bash -n.
	# Cada shell va en su propia sesión, y al terminar se mata el grupo entero: lo que un caso
	# deje en segundo plano (un bucle con &, un coproc) no sobrevive al timeout
	run_shell() {
		local dir="$1" mode="$2" how="$3"
		shift 3
		local -a check=()
		[[ "$how" == "check" ]] && check=(-n)
		local group="$dir/../$(basename "$dir").pgid"

		(
			cd "$dir" || exit 99
			local -a envv=(env -i PATH="$PATH" HOME="$dir" TERM=dumb LANG=C.UTF-8 LC_ALL=C.UTF-8 ${EXTRA_ENV:+"$EXTRA_ENV"})
			local -a guard=(setsid -w bash -c 'echo $$ > "$0"; exec "$@"' "$group" timeout -s KILL "$TIMEOUT")
			case "$mode" in
				c)		"${guard[@]}" "${envv[@]}" "$@" "${check[@]}" -c "$(cat ../caso.sh)" < /dev/null ;;
				script)	cp ../caso.sh caso.sh && "${guard[@]}" "${envv[@]}" "$@" "${check[@]}" caso.sh < /dev/null
						local rc=$?
						rm -f caso.sh
						exit "$rc" ;;
				stdin)	"${guard[@]}" "${envv[@]}" "$@" "${check[@]}" < ../caso.sh ;;
			esac
		) > "$dir/../$(basename "$dir").out" 2> "$dir/../$(basename "$dir").err"
		echo $? > "$dir/../$(basename "$dir").rc"
		[[ -s "$group" ]] && kill -KILL -- "-$(cat "$group")" 2> /dev/null
		rm -f "$group"
	}

	# Mensajes de error de sintaxis, con el prefijo de bash normalizado.
	syntax_lines() {
		sed -e 's/^bash: /42sh: /' "$1" | grep -aE 'syntax error|unexpected EOF|unexpected end of file|here-document at line|: line [0-9]+: `'
	}

	# Listado de los ficheros creados en el directorio y su contenido.
	dir_snapshot() {
		(cd "$1" && find . -type f | LC_ALL=C sort | while read -r file; do
			echo "== $file"
			cat -v "$file"
		done)
	}

	# Busca crashes, timeouts e informes de los sanitizers en la ejecución de 42sh.
	memory_problem() {
		local base="$1" rc
		rc="$(cat "$base.rc")"
		if grep -aqE 'AddressSanitizer|LeakSanitizer|runtime error:' "$base.err"; then echo "informe de sanitizer"; return 0; fi
		if ((rc == 137)); then echo "timeout de ${TIMEOUT}s"; return 0; fi
		if ((rc > 128 && rc < 160)); then echo "terminado por la señal $((rc - 128))"; return 0; fi
		return 1
	}

#pragma endregion

#pragma region "Casos"

	# Deja el resultado del caso en su directorio: "ok", o las líneas del fallo. Main los
	# cuenta y los escribe en orden cuando han terminado todos
	report() {
		local status="$1" file="$2" desc="$3" reason="$4" case_dir="$5"
		if [[ "$status" == "ok" ]]; then
			echo ok > "$case_dir/result"
			return
		fi
		{
			printf '%sFALLO%s %s%s:%s %s %s(%s)%s\n' "$C_FAIL" "$C_NC" "$C_DIM" "$(basename "$file")" "$C_NC" "$desc" "$C_DIM" "$reason" "$C_NC"
			if ((VERBOSE)); then
				awk '{ print "\t| " $0 }' "$case_dir/caso.sh"
				[[ -s "$case_dir/diff" ]] && sed 's/^/\t/' "$case_dir/diff"
			fi
		} > "$case_dir/result"
		if ((KEEP)); then
			local keep_dir="$ROOT/tests/parser/fallos/$(basename "$case_dir")"
			mkdir -p "$(dirname "$keep_dir")" && rm -rf "$keep_dir" && cp -r "$case_dir" "$keep_dir"
		fi
	}

	run_case() {
		local file="$1" kind="$2" mode="$3" gen="$4" desc="$5" body="$6" index="$7"
		local case_dir="$TMP_ROOT/$(basename "$file" .txt)-$index"
		mkdir -p "$case_dir/bash" "$case_dir/42sh"

		local expected_dump=""
		if [[ "$kind" == "tokens" || "$kind" == "ast" || "$kind" == "mejora" ]]; then
			expected_dump="${body#*$'\n'@@$'\n'}"
			[[ "$body" == *$'\n'@@ ]] && expected_dump=""
			body="${body%%$'\n'@@*}"
		fi

		if [[ -n "$gen" ]]; then
			"$BASH_REF" -c "$body" > "$case_dir/caso.sh"
		else
			printf '%s' "$body" > "$case_dir/caso.sh"
			[[ "$mode" != "c" ]] && printf '\n' >> "$case_dir/caso.sh"
		fi

		if [[ "$kind" == "tokens" ]]; then
			EXTRA_ENV="SH42_DEBUG_TOKENS=1" run_shell "$case_dir/42sh" "$mode" run "$SH42"
		elif [[ "$kind" == "ast" ]]; then
			EXTRA_ENV="SH42_DEBUG_AST=1" run_shell "$case_dir/42sh" "$mode" run "$SH42"
		else
			run_shell "$case_dir/42sh" "$mode" run "$SH42"
		fi
		local problem
		if problem="$(memory_problem "$case_dir/42sh")"; then
			sed 's/^/42sh stderr: /' "$case_dir/42sh.err" | head -40 > "$case_dir/diff"
			report fail "$file" "$desc" "$problem" "$case_dir"
			return
		fi

		if [[ "$kind" == "tokens" || "$kind" == "ast" ]]; then
			printf '%s\n' "$expected_dump" > "$case_dir/esperado"
			if ! diff -u --label esperado --label 42sh "$case_dir/esperado" "$case_dir/42sh.out" > "$case_dir/diff"; then
				report fail "$file" "$desc" "volcado distinto" "$case_dir"
				return
			fi
			report ok "" "" "" "$case_dir"
			return
		fi

		if [[ "$kind" == "sintaxis" ]]; then
			run_shell "$case_dir/bash" "$mode" check "$BASH_REF"
			syntax_lines "$case_dir/bash.err" > "$case_dir/esperado"
			syntax_lines "$case_dir/42sh.err" > "$case_dir/obtenido"
			if [[ "$(cat "$case_dir/bash.rc")" == "0" ]]; then
				if ! diff -u --label bash --label 42sh "$case_dir/esperado" "$case_dir/obtenido" > "$case_dir/diff"; then
					report fail "$file" "$desc" "bash la acepta y 42sh da otros errores o avisos" "$case_dir"
					return
				fi
			else
				if ! diff -u --label bash --label 42sh "$case_dir/esperado" "$case_dir/obtenido" > "$case_dir/diff"; then
					report fail "$file" "$desc" "mensajes de error distintos" "$case_dir"
					return
				fi
				if [[ "$(cat "$case_dir/42sh.rc")" != "2" ]]; then
					echo "código de salida: esperado 2, obtenido $(cat "$case_dir/42sh.rc")" > "$case_dir/diff"
					report fail "$file" "$desc" "código de salida" "$case_dir"
					return
				fi
			fi
			report ok "" "" "" "$case_dir"
			return
		fi

		{
			echo "rc: $(cat "$case_dir/42sh.rc")"
			echo "--- stdout"
			cat -v "$case_dir/42sh.out"
			echo "--- stderr"
			cat -v "$case_dir/42sh.err"
			echo "--- ficheros"
			dir_snapshot "$case_dir/42sh"
		} > "$case_dir/obtenido"

		# Una mejora se compara con lo escrito en el caso, no con bash
		local reference="bash"
		if [[ "$kind" == "mejora" ]]; then
			reference="esperado"
			# Lo esperado se escribe en texto normal; se pasa por cat -v como la salida
			printf '%s\n' "$expected_dump" | cat -v > "$case_dir/esperado"
		else
			run_shell "$case_dir/bash" "$mode" run "$BASH_REF"
			{
				echo "rc: $(cat "$case_dir/bash.rc")"
				echo "--- stdout"
				cat -v "$case_dir/bash.out"
				echo "--- stderr"
				sed -e 's/^bash: /42sh: /' "$case_dir/bash.err" | cat -v
				echo "--- ficheros"
				dir_snapshot "$case_dir/bash"
			} > "$case_dir/esperado"
		fi
		if ! diff -u --label "$reference" --label 42sh "$case_dir/esperado" "$case_dir/obtenido" > "$case_dir/diff"; then
			report fail "$file" "$desc" "salida distinta" "$case_dir"
			return
		fi
		report ok "" "" "" "$case_dir"
	}

	# Lee un fichero de casos y ejecuta cada uno.
	run_file() {
		local file="$1" line header="" body="" index=0
		local -a lines
		mapfile -t lines < "$file"
		lines+=("@ fin:")

		for line in "${lines[@]}"; do
			if [[ "$line" == "@ "* ]]; then
				if [[ -n "$header" ]]; then
					((index++))
					# Quitar las líneas vacías del final del cuerpo.
					while [[ "$body" == *$'\n' ]]; do body="${body%$'\n'}"; done
					local spec="${header#@ }" desc
					desc="${spec#*: }"
					spec="${spec%%:*}"
					local kind="" mode="c" gen="" word
					for word in $spec; do
						case "$word" in
							sintaxis|salida|tokens|ast|mejora)	kind="$word" ;;
							c|script|stdin)		mode="$word" ;;
							gen)				gen=1 ;;
							*)					echo "$file: cabecera no válida: $header" >&2; exit 2 ;;
						esac
					done
					if [[ -z "$kind" ]]; then echo "$file: falta el tipo en: $header" >&2; exit 2; fi
					# Hasta JOBS casos a la vez, cada uno en su directorio
					while (($(jobs -rp | wc -l) >= JOBS)); do wait -n; done
					CASES+=("$TMP_ROOT/$(basename "$file" .txt)-$index")
					run_case "$file" "$kind" "$mode" "$gen" "$desc" "$body" "$index" &
				fi
				header="$line"
				body=""
				continue
			fi
			if [[ -n "$header" ]]; then
				if [[ -z "$body" ]]; then body="$line"; else body+=$'\n'"$line"; fi
			fi
		done
	}

#pragma endregion

#pragma region "Main"

	CASES=()
	for file in "$@"; do
		run_file "$file"
	done
	wait

	for case_dir in "${CASES[@]}"; do
		if [[ "$(head -1 "$case_dir/result" 2>/dev/null)" == "ok" ]]; then
			((passed++))
			continue
		fi
		((failed++))
		if [[ -s "$case_dir/result" ]]; then cat "$case_dir/result"
		else printf '%sFALLO%s %s (sin resultado)\n' "$C_FAIL" "$C_NC" "$(basename "$case_dir")"; fi
	done

	total=$((passed + failed))
	if ((failed == 0)); then
		printf '%s%d/%d casos correctos%s\n' "$C_OK" "$passed" "$total" "$C_NC"
	else
		printf '\n%d/%d casos correctos, %s%d fallos%s\n' "$passed" "$total" "$C_FAIL" "$failed" "$C_NC"
	fi
	((failed == 0))

#pragma endregion
