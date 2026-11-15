#!/usr/bin/env bash
#
# Lanza 42sh para ensayar la evaluación a mano.
#
# Uso:	docs/evaluacion/lanzar.sh						bajo valgrind, con programas.supp
#		SIN_SUPRESIONES=1 docs/evaluacion/lanzar.sh		el mismo valgrind, sin supresiones
#		SIN_VALGRIND=1 docs/evaluacion/lanzar.sh			sin valgrind (emacs y vim van mucho más rápidos)
#
# La hoja (docs/evaluacion/hoja-basica.md) solo pide vigilar la memoria con top. El valgrind de aquí es
# el que suelen usar los evaluadores, con las opciones más duras.
#
# Con --trace-children valgrind vigila también los programas que lanza 42sh (ls, sort, emacs...)
# y avisa de sus fugas, que no son nuestras. programas.supp las suprime (todo lo de /usr/bin,
# /usr/sbin, /bin y /sbin, y termcap), como el script leaks de la raíz; las de 42sh siguen saliendo. Los
# descriptores abiertos no se pueden suprimir: los de los programas siguen apareciendo.
#
# HOME es /tmp/42sh-evaluacion (o EVAL_HOME), y se conserva entre sesiones: así se puede
# comprobar que el historial sobrevive a un reinicio sin tocar el ~/.42sh_history de verdad.
# El shell empieza en $HOME/trabajo, donde las pruebas crean sus ficheros (fifo, test_file...).
# Dentro, $EVAL es esta carpeta: ". $EVAL/senales.sh" o "$EVAL/script.sh".

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SH42="$ROOT/42sh"

if [[ ! -x "$SH42" ]]; then
	echo "lanzar.sh: no está $SH42; compila antes con make" >&2
	exit 1
fi

export HOME="${EVAL_HOME:-/tmp/42sh-evaluacion}"
export EVAL="$ROOT/docs/evaluacion"
mkdir -p "$HOME/trabajo"
cd "$HOME/trabajo" || exit 1

if [[ -n "$SIN_VALGRIND" ]]; then
	exec "$SH42" "$@"
fi

# Con las supresiones, salvo con SIN_SUPRESIONES=1
# (programas-3.21.supp solo con valgrind 3.21 o posterior: uno anterior no conoce sus tipos)
SUPPRESSIONS=(--suppressions="$ROOT/tests/valgrind/programas.supp")
VERSION="$(valgrind --version 2>/dev/null)"; VERSION="${VERSION#valgrind-}"
if [[ "$(printf '%s\n' 3.21 "$VERSION" | sort -V | head -1)" == 3.21 ]]; then
	SUPPRESSIONS+=(--suppressions="$ROOT/tests/valgrind/programas-3.21.supp")
fi
[[ -n "$SIN_SUPRESIONES" ]] && SUPPRESSIONS=()
exec valgrind "${SUPPRESSIONS[@]}" --leak-check=full --show-leak-kinds=all --track-fds=yes --trace-children=yes --num-callers=500 -q "$SH42" "$@"
