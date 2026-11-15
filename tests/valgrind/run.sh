#!/usr/bin/env bash
#
# Pasa las baterías del parser, del shell, del editor y del control de trabajos con 42sh
# bajo valgrind, con las opciones del script leaks, y revisa el informe de cada proceso.
#
# Uso:	tests/valgrind/run.sh [parser] [shell] [editor] [jobs]
#		Sin argumentos, ejecuta las cuatro.
#		Las baterías van en paralelo (JOBS, ver los runners). El editor, que espera tiempos fijos
#		y bajo valgrind va lento, usa 6 tests a la vez salvo que se defina JOBS.
#
# Variables:
#		SH42	binario a probar (por defecto, ./42sh en la raíz del repositorio)
#
# Cada proceso deja su informe en un fichero aparte, así que la salida que comparan
# los tests no cambia. Un proceso falla si su informe tiene errores de memoria,
# bloques sin liberar, aunque sigan alcanzables, o descriptores abiertos al salir.
# Los informes que fallan se copian a tests/valgrind/fallos/.
#
# Un informe sin resumen del heap es de un proceso que terminó con SIGKILL, como hacen algunos
# tests del editor: valgrind no llega a escribirlo y no cuenta como fallo. Un proceso que muere
# por otra señal (un hijo al que llega kill antes del exec, uno que escribe en una tubería
# cerrada) tampoco puede liberar nada, como en bash: de él solo cuentan los errores de memoria.
#
# En la batería jobs fallan los tests de Ctrl+Z: un proceso bajo valgrind no se detiene con
# SIGTSTP, tampoco lanzado desde bash. Cuentan sus informes, no esos resultados.
#
# Con --trace-children, también se vigilan los programas que lanza 42sh. Sus fugas
# las suprime programas.supp, pero no sus descriptores: un descriptor interno de 42sh
# (del 10 en adelante) que llegue a un programa cuenta como fallo. Los del 3 al 9 que
# hereda un programa son los que el usuario ha pedido, y bash se los pasa igual.

#pragma region "Configuración"

	ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
	SH42="$(realpath "${SH42:-$ROOT/42sh}" 2>/dev/null)"
	# programas-3.21.supp solo con valgrind 3.21 o posterior: uno anterior no conoce sus tipos
	SUPP="--suppressions=\"$ROOT/tests/valgrind/programas.supp\""
	VERSION="$(valgrind --version 2>/dev/null)"; VERSION="${VERSION#valgrind-}"
	if [[ "$(printf '%s\n' 3.21 "$VERSION" | sort -V | head -1)" == 3.21 ]]; then
		SUPP+=" --suppressions=\"$ROOT/tests/valgrind/programas-3.21.supp\""
	fi
	FAILS="$ROOT/tests/valgrind/fallos"

	if ! command -v valgrind > /dev/null; then
		echo "run.sh: valgrind no está instalado" >&2
		exit 2
	fi
	if [[ ! -x "$SH42" ]]; then
		echo "run.sh: no se encuentra el binario de 42sh; compila con make o define SH42" >&2
		exit 2
	fi

	if (($# == 0)); then
		set -- parser shell editor jobs
	fi

	if [[ -t 1 ]]; then
		C_OK=$'\e[32m' C_FAIL=$'\e[31m' C_DIM=$'\e[2m' C_NC=$'\e[0m'
	else
		C_OK='' C_FAIL='' C_DIM='' C_NC=''
	fi

	TMP_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/42sh-valgrind.XXXXXX")"
	trap 'rm -rf "$TMP_ROOT"' EXIT

	status=0

#pragma endregion

#pragma region "Envoltorio"

	# Crea un ejecutable que lanza 42sh bajo valgrind con el informe en <logs>/<pid>.log
	make_wrapper() {
		local wrapper="$1" logs="$2"
		cat > "$wrapper" <<-EOF
			#!/bin/bash
			exec valgrind $SUPP --leak-check=full --show-leak-kinds=all --track-fds=yes --trace-children=yes --num-callers=500 --log-file="$logs/%p.log" "$SH42" "\$@"
		EOF
		chmod +x "$wrapper"
	}

#pragma endregion

#pragma region "Informes"

	# Devuelve éxito si el informe tiene algún descriptor abierto que cuente. No cuentan el del
	# propio informe ni los heredados del 3 al 9: son los que el usuario pide para un programa
	# (cat 3<<FIN, exec 4>f y después un comando), y bash se los pasa igual. Sí cuentan los
	# heredados a partir del 10, el rango de los internos de 42sh, que nunca deben llegar a un
	# programa, y todos los que el proceso abre por su cuenta, que salen con su traza. La
	# excepción son las tuberías del 10 al 63 (valgrind no les pone nombre): las de <(...) y
	# >(...), que como en bash van al libre más alto por debajo del 64 y son para el programa
	# (cat /dev/fd/63). Los internos van del 255 hacia abajo
	open_fds() {
		awk -v logs="$2/" '
			/Open (file descriptor|AF_)/ {
				if (pending) { found = 1 }
				pending = 0
				if (index($0, logs)) next
				fd = $0; sub(/.*Open [^0-9]*/, "", fd); sub(/[^0-9].*/, "", fd)
				pending = 1; number = fd + 0
				unnamed = ($0 ~ /Open file descriptor [0-9]+:[ \t]*$/)
				next
			}
			pending && /<inherited from parent>/ { if (number >= 10 && !(unnamed && number < 64)) found = 1; pending = 0; next }
			pending && /(at|by) 0x/ { found = 1; pending = 0; next }
			END { if (pending) found = 1; exit(found ? 0 : 1) }
		' "$1"
	}

	# Motivo por el que un informe falla, o nada si está limpio. El descriptor del propio
	# informe aparece abierto en todos, heredado del envoltorio, y no cuenta. Un proceso muerto
	# por una señal solo falla por errores de memoria
	log_problem() {
		local log="$1" logs="$2"
		if grep -qE 'Invalid (read|write|free)|uninitialised|Conditional jump|Syscall param|Mismatched free|overlap' "$log"; then echo "errores de memoria"; return; fi
		grep -q 'Process terminating with default action of signal' "$log" && return
		if grep -q 'loss record' "$log"; then echo "memoria sin liberar"; return; fi
		if open_fds "$log" "$logs"; then echo "descriptores abiertos"; return; fi
	}

	# Revisa los informes de una batería y copia los que fallan
	check_logs() {
		local name="$1" logs="$2" log problem
		local total=0 killed=0 signaled=0 failed=0
		for log in "$logs"/*.log; do
			[[ -e "$log" ]] || continue
			((total++))
			if ! grep -q 'HEAP SUMMARY' "$log"; then
				((killed++))
				continue
			fi
			grep -q 'Process terminating with default action of signal' "$log" && ((signaled++))
			problem="$(log_problem "$log" "$logs")"
			[[ -z "$problem" ]] && continue
			((failed++))
			mkdir -p "$FAILS/$name"
			cp "$log" "$FAILS/$name/"
			printf '%sFALLO%s %s%s:%s %s %s(%s)%s\n' "$C_FAIL" "$C_NC" "$C_DIM" "$name" "$C_NC" "$(basename "$log")" "$C_DIM" "$problem" "$C_NC"
		done
		if ((failed == 0)); then
			printf '%svalgrind %s: %d procesos limpios%s' "$C_OK" "$name" "$((total - killed))" "$C_NC"
		else
			printf '%svalgrind %s: %d de %d procesos con problemas%s' "$C_FAIL" "$name" "$failed" "$((total - killed))" "$C_NC"
			status=1
		fi
		((killed)) && printf ' %s(%d terminados con SIGKILL, sin informe)%s' "$C_DIM" "$killed" "$C_NC"
		((signaled)) && printf ' %s(%d muertos por otra señal: solo cuentan sus errores de memoria)%s' "$C_DIM" "$signaled" "$C_NC"
		printf '\n'
	}

#pragma endregion

#pragma region "Baterías"

	run_suite() {
		local name="$1" logs="$TMP_ROOT/$1"
		mkdir -p "$logs"
		make_wrapper "$TMP_ROOT/42sh-$name" "$logs"

		case "$name" in
			parser)	SH42="$TMP_ROOT/42sh-$name" TIMEOUT=60 "$ROOT/tests/parser/run.sh" ;;
			shell)	SH42="$TMP_ROOT/42sh-$name" TIMEOUT=60 "$ROOT/tests/shell/run.sh" ;;
			editor)	SH42="$TMP_ROOT/42sh-$name" JOBS="${JOBS:-6}" "$ROOT/tests/editor/venv/bin/python" "$ROOT/tests/editor/run.py" ;;
			jobs)	SH42="$TMP_ROOT/42sh-$name" SH42_SLOW=4 "$ROOT/tests/editor/venv/bin/python" "$ROOT/tests/jobs/run.py" ;;
			*)		echo "run.sh: batería desconocida: $name" >&2; exit 2 ;;
		esac
		# Los fallos de comparación ya los ha contado la propia batería
		(($? != 0)) && status=1
		check_logs "$name" "$logs"
	}

#pragma endregion

#pragma region "Main"

	rm -rf "$FAILS"
	for suite in "$@"; do
		run_suite "$suite"
	done
	exit "$status"

#pragma endregion
