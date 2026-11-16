#!/usr/bin/env bash
#
# Fuzzing con libFuzzer: el lexer y el parser (tests/fuzz/parser.c) o las expansiones, la
# aritmética y los patrones (tests/fuzz/expand.c). Compila con make fuzz si hace falta.
# Con exec, el ejecutor con AFL++: el shell entero, en un entorno acotado (make afl).
#
# Uso:	tests/fuzz/run.sh [parser|expand|exec] [segundos] [opciones del fuzzer...]
#		Sin objetivo, el parser. Sin segundos, corre 10 minutos. Un caso guardado se
#		reproduce con ./42sh-fuzz tests/fuzz/fallos/<fichero>, o con ./42sh-fuzz-expand
#		si su nombre empieza por expand-
#		tests/fuzz/run.sh exec <fichero>
#		Reproduce un caso del ejecutor (los que empiezan por exec-) en el mismo entorno,
#		con la traza de ASan resuelta
#
# Variables:
#		JOBS		procesos en paralelo (por defecto, 1)
#
# Los corpus están en tests/fuzz/corpus, tests/fuzz/corpus-expand y tests/fuzz/corpus-exec, y
# no se suben. La primera vez se llenan con los casos de tests/parser/casos (el del parser,
# cada uno en los modos del arnés y con extglob y alias activos o no), con las líneas de
# tests/shell/casos (el de las expansiones, en cada contexto de expand.c) y con los casos
# enteros de tests/shell/casos y las semillas de tests/fuzz/semillas-exec.txt (el del ejecutor). Los fallos, cuelgues y fugas quedan en
# tests/fuzz/fallos.
#
# El ejecutor: cada entrada es un script que 42sh-afl ejecuta en un proceso nuevo, sin
# execve, con 64 procesos como mucho y con kill y ulimit acotados (src/internal/sandbox.c).
# AFL corre en espacios de nombres propios de usuario, PID, montajes y red (unshare), con tmpfs
# sobre /tmp, /home, /mnt, /run, /var/tmp y /dev/shm: ni un kill -1 ni un > fichero llegan
# fuera, ni un /dev/tcp sale de la máquina. El PATH está vacío. Un hijo que muere por una señal de fallo hace abortar al shell,
# y LeakSanitizer mira las fugas de cada proceso al salir. El estado de AFL queda en
# tests/fuzz/afl, y una vuelta nueva sigue donde lo dejó la anterior.

#pragma region "Configuración"

	ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
	TARGET=parser
	if [ "$1" = parser ] || [ "$1" = expand ] || [ "$1" = exec ]; then
		TARGET="$1"
		shift
	fi
	FAILS="$ROOT/tests/fuzz/fallos"
	DICT="$ROOT/tests/fuzz/shell.dict"
	REPRODUCE=
	if [ "$TARGET" = exec ] && [ -f "$1" ]; then
		REPRODUCE="$(realpath "$1")"
		shift
	fi
	SECONDS_TOTAL="${1:-600}"
	JOBS="${JOBS:-1}"
	[ $# -gt 0 ] && shift

	if [ "$TARGET" = exec ]; then
		FUZZ="$ROOT/42sh-afl"
		CORPUS="$ROOT/tests/fuzz/corpus-exec"
		STATE="$ROOT/tests/fuzz/afl"
		PREFIX="$FAILS/exec-"
	elif [ "$TARGET" = expand ]; then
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

	# Cada caso de tests/shell/casos entero, como un script, y las semillas de
	# tests/fuzz/semillas-exec.txt, con el mismo formato
	seed_exec() {
		awk -v out="$CORPUS" '
			/^@@/	{ body = 0; next }
			/^@ /	{ count++; body = 1; next }
			body	{ print > (out "/" count) }
		' "$ROOT"/tests/shell/casos/*.txt "$ROOT"/tests/fuzz/semillas-exec.txt
	}

#pragma endregion

#pragma region "Executor"

	# Ejecuta la orden en los espacios de nombres propios, con los ficheros del fuzzing en
	# /tmp/afl: bin (el binario y el diccionario), in (el corpus), out (el estado de AFL) y
	# work (el directorio de trabajo y HOME de las entradas)
	sandbox() {
		unshare --user --map-root-user --pid --mount --net --fork --mount-proc --kill-child=SIGKILL \
			bash -c '
				set -e
				root="$1" corpus="${2#"$1"/}" state="${3#"$1"/}"
				shift 3
				# El repositorio puede estar en /tmp: se ve desde /mnt/src mientras se monta
				mount -t tmpfs tmpfs /mnt
				mkdir /mnt/src
				mount --bind "$root" /mnt/src
				mount -t tmpfs -o size=2g,mode=1777 tmpfs /tmp
				mkdir -p /tmp/afl/bin /tmp/afl/in /tmp/afl/out /tmp/afl/work
				cp /mnt/src/42sh-afl /mnt/src/tests/fuzz/shell.dict /tmp/afl/bin/
				mount --bind "/mnt/src/$corpus" /tmp/afl/in
				mount --bind "/mnt/src/$state" /tmp/afl/out
				umount /mnt/src
				for dir in /home /mnt /run /var/tmp /dev/shm; do
					[ -d "$dir" ] && mount -t tmpfs -o size=64m tmpfs "$dir"
				done
				cd /tmp/afl/work
				exec "$@"
			' sandbox "$ROOT" "$CORPUS" "$STATE" "$@"
	}

	# El entorno de las entradas: sin PATH, con LeakSanitizer, y con malloc devolviendo NULL
	# en vez de abortar cuando no hay memoria, como glibc
	SANDBOX_ENV=(
		HOME=/tmp/afl/work PATH= LANG=C.UTF-8 TERM=dumb
		ASAN_OPTIONS=abort_on_error=1:symbolize=0:detect_leaks=1:allocator_may_return_null=1
		UBSAN_OPTIONS=halt_on_error=1:abort_on_error=1:print_stacktrace=1
	)

	# Una entrada guardada, con la traza resuelta
	reproduce() {
		cp "$REPRODUCE" "$STATE/.reproduce"
		sandbox env -i "${SANDBOX_ENV[@]}" \
			ASAN_OPTIONS=detect_leaks=1:allocator_may_return_null=1:symbolize=1 \
			ASAN_SYMBOLIZER_PATH="$(command -v llvm-symbolizer-17 llvm-symbolizer | head -1)" \
			/tmp/afl/bin/42sh-afl /tmp/afl/out/.reproduce
		local status=$?
		rm -f "$STATE/.reproduce"
		echo "rc: $status"
	}

	# Un principal y JOBS - 1 secundarios, que comparten lo que encuentran. Lo que hace caer al
	# shell se copia a tests/fuzz/fallos/exec-<sha1>
	fuzz_exec() {
		local afl=(
			-i /tmp/afl/in -o /tmp/afl/out -x /tmp/afl/bin/shell.dict
			-t 2000 -V "$SECONDS_TOTAL" "$@" -- /tmp/afl/bin/42sh-afl @@
		)
		local afl_env=(
			AFL_SKIP_CPUFREQ=1 AFL_I_DONT_CARE_ABOUT_MISSING_CRASHES=1 AFL_AUTORESUME=1
			AFL_NO_WARN_INSTABILITY=1 AFL_FORKSRV_INIT_TMOUT=20000
		)
		local ui=()
		[ -t 1 ] || ui=(AFL_NO_UI=1)

		# shellcheck disable=SC2016
		sandbox env -i "${SANDBOX_ENV[@]}" "${afl_env[@]}" "${ui[@]}" /bin/bash -c '
			jobs="$1"
			shift
			for ((i = 1; i < jobs; i++)); do
				AFL_NO_UI=1 /usr/bin/afl-fuzz -S "s$i" "$@" > /dev/null 2>&1 &
			done
			/usr/bin/afl-fuzz -M main "$@"
			wait
		' fuzz "$JOBS" "${afl[@]}" || return 1

		local found=0
		for crash in "$STATE"/*/crashes/id:*; do
			[ -f "$crash" ] || continue
			local name
			name="$PREFIX$(sha1sum "$crash" | cut -c1-16)"
			[ -f "$name" ] || { cp "$crash" "$name"; found=$((found + 1)); }
		done
		local hangs
		hangs="$(find "$STATE" -path '*/hangs/id:*' 2>/dev/null | wc -l)"
		echo "Fallos nuevos: $found (en $FAILS, exec-*). Cuelgues: $hangs (en $STATE/*/hangs)"
	}

#pragma endregion

#pragma region "Main"

	cd "$ROOT" || exit 1
	if [ "$TARGET" = exec ]; then
		make -s afl > /dev/null || exit 1
		mkdir -p "$CORPUS" "$FAILS" "$STATE"
		[ -z "$(ls -A "$CORPUS")" ] && seed_exec
		if [ -n "$REPRODUCE" ]; then reproduce; else fuzz_exec "$@"; fi
		exit
	fi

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
