"""Tests del editor de línea en un terminal emulado.

Uso:	tests/editor/venv/bin/python tests/editor/run.py [-v] [nombre...]
		Sin nombres, ejecuta todos los tests.

Variables:
		SH42	binario a probar (por defecto, ./42sh en la raíz del repositorio)

Necesita pyte: python3 -m venv tests/editor/venv && tests/editor/venv/bin/pip install pyte wcwidth
Los tests de escrituras necesitan strace.
"""

import os
import re
import shutil
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from term import Term  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SH42 = os.path.abspath(os.environ.get("SH42", os.path.join(ROOT, "42sh")))

#pragma region "Utilidades"


def start(cols, rows, home, strace_log=None):
	term = Term([SH42], cols, rows, home, strace_log=strace_log)
	term.pump(quiet=0.6)
	return term


def prompt_row(term):
	"""Texto de la fila del cursor hasta el cursor: el prompt, si la línea está vacía."""
	row, col = term.cursor()
	return term.lines()[row][:col]


def history_lines(home):
	path = os.path.join(home, ".42sh_history")
	if not os.path.exists(path):
		return []
	# Cada entrada es "marca de tiempo\x1flongitud\x1fcomando".
	with open(path, encoding="utf-8", errors="replace") as history:
		return [line.split("\x1f", 2)[-1] for line in history.read().splitlines()]


#pragma endregion

#pragma region "Tests"


def test_ancho_ultima_columna(home):
	"""Un carácter ancho que no cabe en la última columna pasa a la fila siguiente y se puede editar."""
	cols = 20
	term = start(cols, 12, home)
	term.action("set -o multiwidth_chars\r", quiet=0.4)
	_, col = term.cursor()
	term.action("a" * (cols - 1 - col))
	for keys in ["漢", "b", "\x1b[D", "X"]:
		term.action(keys)
	row, col = term.cursor()
	line = term.lines()[row]
	term.close()
	if line.startswith("漢Xb") and col == 3:
		return True, ""
	return False, f"fila {line!r}, cursor en la columna {col}; se esperaba '漢Xb' con el cursor en la columna 3"


def test_linea_mas_alta_que_la_pantalla(home):
	"""Una línea de 120 caracteres en una pantalla de 20x6 se puede editar con Ctrl+A."""
	term = start(20, 6, home)
	term.action("echo " + "a" * 115, quiet=0.4)
	term.action("\x01")
	term.action("\x06" * 5)
	term.action("X")

	# Con el cursor cerca del principio, la ventana visible tiene que mostrar el
	# comienzo de la línea, con "echo X" justo antes del cursor y las "a" detrás.
	row, col = term.cursor()
	screen = term.text()
	position = row * 20 + col
	screen_ok = screen[:position].endswith("echo X") and screen[position:].startswith("aaaa")

	term.action("\r", quiet=0.4)
	term.action("history -w\r", quiet=0.4)
	term.close()
	expected = "echo X" + "a" * 115
	history = history_lines(home)
	if not screen_ok:
		return False, f"pantalla corrupta, cursor en {(row, col)}: {screen[:60]!r}..."
	if expected in history:
		return True, ""
	last = history[-1] if history else "(historial vacío)"
	return False, f"en el historial: {last!r}"


def test_pegar_varias_lineas(home):
	"""Pegar tres comandos de una vez ejecuta los tres, en orden."""
	term = start(80, 24, home)
	term.paste("echo uno\recho dos\recho tres\r")
	term.action("\r", quiet=0.4)
	lines = term.lines()
	term.close()

	# La salida de cada echo es la palabra sin "echo " delante. Se busca así para no
	# depender de que la salida empiece en una fila limpia.
	def output_row(word):
		for index, line in enumerate(lines):
			if re.search(rf"(?<!echo ){word}", line):
				return index
		return -1

	rows = {word: output_row(word) for word in ("uno", "dos", "tres")}
	missing = [word for word, row in rows.items() if row < 0]
	if missing:
		return False, "no aparece la salida de: " + ", ".join(missing)
	if rows["uno"] < rows["dos"] < rows["tres"]:
		return True, ""
	return False, "las salidas no están en orden"


def test_salida_debajo_del_prompt(home):
	"""Con el prompt lejos de la última fila, la salida de un comando no pisa la línea del prompt."""
	term = start(80, 24, home)
	row, _ = term.cursor()
	term.action("echo hola\r", quiet=0.4)
	prompt_line = term.lines()[row].rstrip()
	output_line = term.lines()[row + 1].rstrip() if row + 1 < 24 else ""
	term.close()
	if prompt_line.endswith("echo hola") and output_line == "hola":
		return True, ""
	return False, f"fila del prompt {prompt_line!r}, fila siguiente {output_line!r}"


def test_deshacer_emacs(home):
	"""Ctrl+_ en modo emacs deshace lo escrito."""
	term = start(80, 24, home)
	prompt = prompt_row(term)
	term.action("echo hola")
	term.action("\x1f")
	row, _ = term.cursor()
	line = term.lines()[row].rstrip()
	term.close()
	if line == prompt.rstrip():
		return True, ""
	return False, f"la línea queda {line!r}"


def test_deshacer_vi(home):
	"""u en modo comando de vi deshace la inserción."""
	term = start(80, 24, home)
	term.action("set -o vi\r", quiet=0.4)
	prompt = prompt_row(term)
	term.action("echo hola")
	term.action("\x1b", quiet=0.5)
	term.action("u")
	row, _ = term.cursor()
	line = term.lines()[row].rstrip()
	term.close()
	if line == prompt.rstrip():
		return True, ""
	return False, f"la línea queda {line!r}"


def test_escrituras_por_tecla(home):
	"""En una línea de 4000 caracteres, cada tecla hace un solo write()."""
	if not shutil.which("strace"):
		return False, "strace no está instalado"
	log = os.path.join(home, "strace.log")
	term = start(200, 30, home, strace_log=log)
	term.paste("echo " + "a" * 3995, quiet=0.6)
	term.measured("Ctrl+A", "\x01", quiet=0.4)
	term.measured("insertar al principio", "x", quiet=0.4)
	term.measured("Ctrl+E", "\x05", quiet=0.4)
	term.measured("insertar al final", "y", quiet=0.4)
	term.close("\x03exit\r")
	counts = term.write_counts()
	summary = ", ".join(f"{name}: {count}" for name, count in counts.items())
	if all(count == 1 for count in counts.values()):
		return True, summary
	return False, summary


#pragma endregion

#pragma region "Main"


def main():
	args = [arg for arg in sys.argv[1:] if arg != "-v"]
	verbose = "-v" in sys.argv[1:]
	if not os.access(SH42, os.X_OK):
		print(f"run.py: no se encuentra {SH42}; compila con make o define SH42", file=sys.stderr)
		return 2

	tests = [(name[5:], func) for name, func in globals().items() if name.startswith("test_") and callable(func)]
	if args:
		tests = [(name, func) for name, func in tests if name in args]

	passed = 0
	for name, func in tests:
		home = tempfile.mkdtemp(prefix="42sh-editor-")
		try:
			ok, detail = func(home)
		except Exception as error:  # Un test que revienta cuenta como fallo, no detiene el resto.
			ok, detail = False, f"excepción: {error!r}"
		finally:
			shutil.rmtree(home, ignore_errors=True)
		if ok:
			passed += 1
			if verbose:
				print(f"ok    {name}" + (f" ({detail})" if detail else ""))
		else:
			print(f"FALLO {name}: {func.__doc__}\n      {detail}")

	print(f"\n{passed}/{len(tests)} tests correctos")
	return 0 if passed == len(tests) else 1


if __name__ == "__main__":
	sys.exit(main())

#pragma endregion
