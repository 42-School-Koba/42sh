#!/usr/bin/env bash
#
# Lanza 42sh para ensayar la evaluación a mano.
#
# Uso:	doc/evaluacion/lanzar.sh				con el valgrind de la hoja
#		SIN_VALGRIND=1 doc/evaluacion/lanzar.sh	sin valgrind (emacs y vim van mucho más rápidos)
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
export EVAL="$ROOT/doc/evaluacion"
mkdir -p "$HOME/trabajo"
cd "$HOME/trabajo" || exit 1

if [[ -n "$SIN_VALGRIND" ]]; then
	exec "$SH42" "$@"
fi

# El comando que sugiere la hoja, tal cual
exec valgrind --leak-check=full --show-leak-kinds=all --track-fds=yes --trace-children=yes -q "$SH42" "$@"
