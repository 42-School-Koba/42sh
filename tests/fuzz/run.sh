#!/usr/bin/env bash
#
# Fuzzing del lexer y del parser con libFuzzer. Compila con make fuzz si hace falta.
#
# Uso:	tests/fuzz/run.sh [segundos] [opciones de libFuzzer...]
#		Sin segundos, corre 10 minutos. Un caso guardado se reproduce con
#		./42sh-fuzz tests/fuzz/fallos/<fichero>
#
# Variables:
#		JOBS		procesos en paralelo (por defecto, 1)
#
# El corpus está en tests/fuzz/corpus y no se sube. La primera vez se llena con los
# casos de tests/parser/casos, cada uno en los cuatro modos del arnés y con extglob y
# alias activos o no (ver tests/fuzz/parser.c). Los fallos, cuelgues y fugas quedan en
# tests/fuzz/fallos.

#pragma region "Configuración"

	ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
	FUZZ="$ROOT/42sh-fuzz"
	CORPUS="$ROOT/tests/fuzz/corpus"
	FAILS="$ROOT/tests/fuzz/fallos"
	DICT="$ROOT/tests/fuzz/shell.dict"
	SECONDS_TOTAL="${1:-600}"
	JOBS="${JOBS:-1}"
	[ $# -gt 0 ] && shift

#pragma endregion

#pragma region "Corpus"

	# Un fichero por caso, con el byte de opciones delante
	seed_corpus() {
		local bodies
		bodies="$(mktemp -d)"

		awk -v out="$bodies" '
			/^@@/	{ body = 0; next }
			/^@ /	{ count++; body = 1; next }
			body	{ print > (out "/" count) }
		' "$ROOT"/tests/parser/casos/*.txt

		for body in "$bodies"/*; do
			for flags in 00 03 04 07 08 0b 0c; do
				{ printf "\\x$flags"; cat "$body"; } > "$CORPUS/$(basename "$body")-$flags"
			done
		done
		rm -rf "$bodies"
	}

#pragma endregion

#pragma region "Main"

	cd "$ROOT" || exit 1
	make -s fuzz || exit 1
	mkdir -p "$CORPUS" "$FAILS"
	[ -z "$(ls -A "$CORPUS")" ] && seed_corpus

	exec "$FUZZ" "$CORPUS" \
		-dict="$DICT" \
		-artifact_prefix="$FAILS/" \
		-max_total_time="$SECONDS_TOTAL" \
		-max_len=8192 \
		-timeout=10 \
		-rss_limit_mb=4096 \
		-close_fd_mask=3 \
		-fork="$JOBS" \
		-ignore_crashes=0 \
		"$@"

#pragma endregion
