#!/usr/bin/env bash
#
# Tests del shell: ejecución, redirecciones, expansiones, builtins y mejoras sobre bash.
# Usa el mismo runner que el parser (tests/parser/run.sh), que explica el formato de los casos.
#
# Uso:	tests/shell/run.sh [-v] [-k] [fichero.txt | directorio...]
#		Sin ficheros, ejecuta todos los de tests/shell/casos/.

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"

options=()
while [[ "$1" == -* ]]; do
	options+=("$1")
	shift
done
(($# == 0)) && set -- "$ROOT/tests/shell/casos"

exec "$ROOT/tests/parser/run.sh" "${options[@]}" "$@"
