#!/usr/bin/env bash
#
# Fuzzing con libFuzzer: el lexer y el parser (tests/fuzz/parser.c) o las expansiones, la
# aritmética y los patrones (tests/fuzz/expand.c). Compila con make fuzz si hace falta.
#
# Uso:	tests/fuzz/run.sh [parser|expand] [segundos] [opciones de libFuzzer...]
#		Sin objetivo, el parser. Sin segundos, corre 10 minutos. Un caso guardado se
#		reproduce con ./42sh-fuzz tests/fuzz/fallos/<fichero>, o con ./42sh-fuzz-expand
#		si su nombre empieza por expand-
#
# Variables:
#		JOBS		procesos en paralelo (por defecto, 1)
#
# Los corpus están en tests/fuzz/corpus y tests/fuzz/corpus-expand, y no se suben. La
# primera vez se llenan con los casos de tests/parser/casos (el del parser, cada uno en los
# modos del arnés y con extglob y alias activos o no) y con las líneas de tests/shell/casos
# (el de las expansiones, en cada contexto de expand.c). Los fallos, cuelgues y fugas quedan
# en tests/fuzz/fallos.

#pragma region "Configuración"

	ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
	TARGET=parser
	if [ "$1" = parser ] || [ "$1" = expand ]; then
		TARGET="$1"
		shift
	fi
	FAILS="$ROOT/tests/fuzz/fallos"
	DICT="$ROOT/tests/fuzz/shell.dict"
	SECONDS_TOTAL="${1:-600}"
	JOBS="${JOBS:-1}"
	[ $# -gt 0 ] && shift

	if [ "$TARGET" = expand ]; then
		FUZZ="$ROOT/42sh-fuzz-expand"
		CORPUS="$ROOT/tests/fuzz/corpus-expand"
		PREFIX="$FAILS/expand-"
	else
		FUZZ="$ROOT/42sh-fuzz"
		CORPUS="$ROOT/tests/fuzz/corpus"
		PREFIX="$FAILS/"
	fi

#pragma endregion

#pragma region "Corpus"

	# Un fichero por caso, con el byte de opciones delante
	seed_parser() {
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

	# Cada línea de los casos del shell que lleva una expansión, en los contextos de expand.c:
	# argumentos (también con extglob, set -u, IFS y rutas), asignación, comillas dobles,
	# heredoc, case y redirección. Lo de dentro de $(( )) y (( )), como aritmética
	seed_expand() {
		local lines count=0
		lines="$(mktemp)"

		grep -h -v '^@' "$ROOT"/tests/shell/casos/*.txt | grep -E '[$`~*?{[]' | sort -u > "$lines"
		while IFS= read -r line; do
			count=$((count + 1))
			for flags in 00 08 10 20 48 01 02 03 06 07; do
				printf "\\x$flags%s" "$line" > "$CORPUS/$count-$flags"
			done
		done < "$lines"

		grep -h -o -E '\(\([^()]*(\([^()]*\)[^()]*)*\)\)' "$ROOT"/tests/shell/casos/*.txt | sort -u > "$lines"
		while IFS= read -r line; do
			count=$((count + 1))
			printf '\x04%s' "${line:2:${#line}-4}" > "$CORPUS/$count-04"
		done < "$lines"

		# Patrones con las cadenas que se comparan, con extglob y sin distinguir mayúsculas
		local patterns=('*.c' '[!a-z]*' '@(a|b)*' '!(x)' '+([0-9])' '*(a|ab)*b' '[[:alpha:]]?' '\*' 'ñ*ú')
		for pattern in "${patterns[@]}"; do
			count=$((count + 1))
			printf '\x0d%s\na.c\nabab\n123\nñandú\n*' "$pattern" > "$CORPUS/$count-0d"
			printf '\x8d%s\nA.C\nAbAb' "$pattern" > "$CORPUS/$count-8d"
		done
		rm -f "$lines"
	}

#pragma endregion

#pragma region "Main"

	cd "$ROOT" || exit 1
	make -s fuzz || exit 1
	mkdir -p "$CORPUS" "$FAILS"
	if [ -z "$(ls -A "$CORPUS")" ]; then
		if [ "$TARGET" = expand ]; then seed_expand; else seed_parser; fi
	fi

	exec "$FUZZ" "$CORPUS" \
		-dict="$DICT" \
		-artifact_prefix="$PREFIX" \
		-max_total_time="$SECONDS_TOTAL" \
		-max_len=8192 \
		-timeout=10 \
		-rss_limit_mb=4096 \
		-close_fd_mask=3 \
		-fork="$JOBS" \
		-ignore_crashes=0 \
		"$@"

#pragma endregion
