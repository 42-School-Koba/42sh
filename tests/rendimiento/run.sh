#!/usr/bin/env bash
# Compara el rendimiento de 42sh con bash y dash: tiempo y memoria de una serie de pruebas.
#
#	tests/rendimiento/run.sh [-n veces] [shell...]
#
#	-n veces	repeticiones de cada prueba; se toma la mediana (por defecto, 5)
#	shell...	shells a comparar (por defecto, ./42sh, bash y dash)
#
# Cada prueba es un trozo de shell que se pasa con -c. Las que usan algo que no es POSIX
# (arrays, (( )), [[ ]], ${x//a/b}...) no se pasan a dash. El tiempo es el de reloj de la
# ejecución entera, arranque incluido, y la memoria el máximo residente (GNU time, %M). La
# salida es una tabla en Markdown, con el tiempo de cada shell y la relación 42sh/bash.

set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
VECES=5
while getopts n: opt; do
	case $opt in
		n) VECES=$OPTARG ;;
		*) echo "uso: $0 [-n veces] [shell...]" >&2; exit 2 ;;
	esac
done
shift $((OPTIND - 1))
if (($#)); then SHELLS=("$@"); else SHELLS=("$ROOT/42sh" bash dash); fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

# ── Datos para las pruebas ──────────────────────────────────────────────────

# Un directorio con 20000 ficheros, para los comodines
mkdir -p "$TMP/glob/sub"
(cd "$TMP/glob" && seq -f 'f%05g.txt' 20000 | xargs touch && seq -f 'sub/g%05g.c' 2000 | xargs touch)
# Un fichero de 200000 líneas, para read
seq 200000 | sed 's/$/ campo dos tres/' > "$TMP/lineas.txt"
# Un script de unas 60000 líneas que solo se analiza (-n): funciones, if, case, bucles
{
	for i in $(seq 4000); do
		printf 'f%d() {\n\tif [ "$1" = a ]; then\n\t\techo "uno $1" | tr a b\n' "$i"
		printf '\telif [ "$1" = b ]; then\n\t\tcase $2 in\n\t\t\tx*) echo x ;;\n\t\t\t*) echo y ;;\n\t\tesac\n'
		printf '\tfi\n\tfor j in 1 2 3; do x=$((j * 2)); done\n}\n'
	done
} > "$TMP/grande.sh"

# ── Pruebas: nombre | posix | código ────────────────────────────────────────

PRUEBAS=(
	"Arranque (-c true, x200)|1|ARRANQUE"
	"Bucle while con [ ] y \$(( )), 200000 vueltas|1|i=0; while [ \$i -lt 200000 ]; do i=\$((i + 1)); done"
	"Bucle for (( )), 1000000 vueltas|0|for ((i = 0; i < 1000000; i++)); do :; done"
	"Aritmética: 300000 expresiones|0|x=0; for ((i = 0; i < 300000; i++)); do ((x = (x * 31 + i) % 1000003)); done"
	"Llamadas a funciones, 200000|1|f() { :; }; i=0; while [ \$i -lt 200000 ]; do f \$i; i=\$((i + 1)); done"
	"Concatenar 20000 cadenas|1|s=; i=0; while [ \$i -lt 20000 ]; do s=\"\$s\$i,\"; i=\$((i + 1)); done"
	"Sustituir en una cadena de 150 KB (\${s//a/b})|0|s=\$(printf 'abc%.0s' {1..50000}); for i in 1 2 3 4 5; do t=\${s//a/xy}; done"
	"Patrones en case, 300000|1|i=0; while [ \$i -lt 300000 ]; do case \"x\$i\" in *5*) ;; x1*) ;; *) ;; esac; i=\$((i + 1)); done"
	"[[ ]] con =~ y ==, 100000|0|for ((i = 0; i < 100000; i++)); do [[ \$i =~ ^[0-9]+7\$ ]]; [[ \$i == *3* ]]; done"
	"Array indexado: 100000 elementos y recorrerlo|0|a=(); for ((i = 0; i < 100000; i++)); do a+=(\$i); done; n=0; for x in \"\${a[@]}\"; do ((n += x)); done"
	"Array asociativo: 50000 claves|0|declare -A h; for ((i = 0; i < 50000; i++)); do h[k\$i]=\$i; done; for k in \"\${!h[@]}\"; do :; done"
	"echo y printf a /dev/null, 200000|1|i=0; while [ \$i -lt 100000 ]; do echo \"a \$i\"; printf '%s %d\\n' b \$i; i=\$((i + 1)); done > /dev/null"
	"Órdenes externas (/bin/true), 2000|1|i=0; while [ \$i -lt 2000 ]; do /bin/true; i=\$((i + 1)); done"
	"Pipelines (echo a cat), 1000|1|i=0; while [ \$i -lt 1000 ]; do echo x | cat > /dev/null; i=\$((i + 1)); done"
	"Sustituciones de órdenes \$( ), 2000|1|i=0; while [ \$i -lt 2000 ]; do x=\$(echo \$i); i=\$((i + 1)); done"
	"Leer 200000 líneas con read|1|while read -r a b c d; do :; done < $TMP/lineas.txt"
	"Comodines: 20000 ficheros, x20|1|cd $TMP/glob; i=0; while [ \$i -lt 20 ]; do set -- *.txt; i=\$((i + 1)); done"
	"globstar (**): 22000 rutas, x10|0|cd $TMP/glob; shopt -s globstar; for i in {1..10}; do set -- **; done"
	"Analizar un script de 60000 líneas (-n)|1|ANALIZAR"
)

# ── Medida ──────────────────────────────────────────────────────────────────

# Segundos de reloj de una ejecución
medir() {
	local sh=$1 codigo=$2 inicio fin
	inicio=$EPOCHREALTIME
	case $codigo in
		ARRANQUE) for _ in {1..200}; do "$sh" -c true; done ;;
		ANALIZAR) "$sh" -n "$TMP/grande.sh" ;;
		*) "$sh" -c "$codigo" > /dev/null 2>&1 ;;
	esac
	fin=$EPOCHREALTIME
	echo "$fin $inicio" | awk '{ printf "%.4f\n", $1 - $2 }'
}

mediana() { sort -n | awk '{ v[NR] = $1 } END { print v[int((NR + 1) / 2)] }'; }

# Máximo residente en KB de una ejecución (en el arranque, de un solo -c true)
memoria() {
	local sh=$1 codigo=$2
	case $codigo in
		ARRANQUE) /usr/bin/time -f %M "$sh" -c true 2>&1 > /dev/null | tail -1 ;;
		ANALIZAR) /usr/bin/time -f %M "$sh" -n "$TMP/grande.sh" 2>&1 > /dev/null | tail -1 ;;
		*) /usr/bin/time -f %M "$sh" -c "$codigo" 2>&1 > /dev/null | tail -1 ;;
	esac
}

nombre() { basename "$1"; }

cabecera="| Prueba |"; linea="|---|"
for sh in "${SHELLS[@]}"; do cabecera+=" $(nombre "$sh") |"; linea+="---:|"; done
cabecera+=" 42sh/bash |"; linea+="---:|"
echo "Tiempo en segundos (mediana de $VECES)"
echo
echo "$cabecera"; echo "$linea"

declare -A MEM
for prueba in "${PRUEBAS[@]}"; do
	IFS='|' read -r titulo posix codigo <<< "$prueba"
	fila="| $titulo |"
	declare -A T=()
	for sh in "${SHELLS[@]}"; do
		n=$(nombre "$sh")
		if [[ $posix = 0 && $n = dash ]]; then fila+=" — |"; continue; fi
		t=$(for ((r = 0; r < VECES; r++)); do medir "$sh" "$codigo"; done | mediana)
		T[$n]=$t
		fila+=" $t |"
		MEM[$titulo,$n]=$(memoria "$sh" "$codigo")
	done
	if [[ -n ${T[42sh]-} && -n ${T[bash]-} ]]; then
		fila+=" $(awk -v a="${T[42sh]}" -v b="${T[bash]}" 'BEGIN { if (b > 0) printf "%.2f", a / b; else print "—" }') |"
	else
		fila+=" — |"
	fi
	echo "$fila"
	unset T
done

echo
echo "Memoria máxima residente en MB"
echo
cabecera="| Prueba |"; linea="|---|"
for sh in "${SHELLS[@]}"; do cabecera+=" $(nombre "$sh") |"; linea+="---:|"; done
echo "$cabecera"; echo "$linea"
for prueba in "${PRUEBAS[@]}"; do
	IFS='|' read -r titulo _ _ <<< "$prueba"
	fila="| $titulo |"
	for sh in "${SHELLS[@]}"; do
		m=${MEM[$titulo,$(nombre "$sh")]-}
		if [[ -z $m ]]; then fila+=" — |"; else fila+=" $(awk -v k="$m" 'BEGIN { printf "%.1f", k / 1024 }') |"; fi
	done
	echo "$fila"
done
