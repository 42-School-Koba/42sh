"""Tests del editor de línea en un terminal emulado.

Uso:	tests/editor/venv/bin/python tests/editor/run.py [-v] [nombre...]
		Sin nombres, ejecuta todos los tests.

Variables:
		SH42	binario a probar (por defecto, ./42sh en la raíz del repositorio)
		JOBS	tests a la vez, cada uno en su terminal y su HOME (por defecto, los núcleos)

Necesita pyte: python3 -m venv tests/editor/venv && tests/editor/venv/bin/pip install pyte wcwidth
Los tests de escrituras necesitan strace.
"""

import concurrent.futures
import os
import pwd
import random
import re
import shutil
import signal
import sys
import tempfile
import unicodedata

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from term import Term  # noqa: E402
from wcwidth import wcwidth  # noqa: E402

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
	"""Entradas del fichero de historial, también las de varias líneas."""
	path = os.path.join(home, ".42sh_history")
	if not os.path.exists(path):
		return []
	# Cada entrada es "[marca de tiempo\x1f]longitud\x1fcomando\n", y el comando puede tener saltos de línea.
	with open(path, "rb") as history:
		data = history.read()
	entries, index = [], 0
	while index < len(data):
		fields = data[index:].split(b"\x1f", 2)
		if len(fields) == 3 and fields[1].isdigit():
			length, start = int(fields[1]), index + len(fields[0]) + len(fields[1]) + 2
		elif len(fields) >= 2 and fields[0].isdigit():
			length, start = int(fields[0]), index + len(fields[0]) + 1
		else:
			break
		entries.append(data[start:start + length].decode("utf-8", errors="replace"))
		index = start + length + 1
	return entries


def expected_layout(text, cols):
	"""Filas que tiene que mostrar el terminal y posición tras el texto, con las reglas de xterm."""
	rows, row, col = [[]], 0, 0
	for char in text:
		width = wcwidth(char)
		if width == 0:
			if rows[row]:
				rows[row][-1] += char
			continue
		if col + width > cols:
			rows.append([])
			row, col = row + 1, 0
		rows[row].append(char)
		col += width
	if col == cols:
		row, col = row + 1, 0
	return ["".join(cells) for cells in rows], (row, col)


def expected_cursor_on(text, index, cols):
	"""Dónde se ve el cursor sobre el carácter index: si es ancho y no cabe, al principio de la fila siguiente."""
	_, (row, col) = expected_layout(text[:index], cols)
	if index < len(text) and col + wcwidth(text[index]) > cols:
		return (row + 1, 0)
	return (row, col)


def random_keys(rng, vi):
	"""Secuencia de teclas: caracteres anchos, combinantes y de dos bytes, movimientos y borrados."""
	if not vi:
		keys = ["a", "z", " ", "漢", "é", "e\u0301", "ñ", "\x1b[D", "\x1b[C", "\x01", "\x05",
				"\x7f", "\x1b[3~", "\x0b", "\x15", "\x14", "\x02", "\x06"]
		return ["x"] + [rng.choice(keys) for _ in range(rng.randint(5, 40))]
	keys = ["x"]
	for _ in range(rng.randint(5, 25)):
		if rng.random() < 0.6:
			keys.append(rng.choice(["a", "z", " ", "漢", "é", "e\u0301", "\x7f"]))
		else:
			keys += ["\x1b", rng.choice(["h", "l", "x", "X", "0", "$", "w", "b", "e", "D"]), rng.choice(["i", "a", "A", "I"])]
	return keys


def screen_matches_buffer(home, vi, seed=42, trials=12, cols=20):
	"""Tras cada secuencia, la pantalla y el cursor coinciden con la disposición de la línea aceptada."""
	mark = "¤"
	normalize = lambda text: unicodedata.normalize("NFC", text)  # pyte une los combinantes en NFC
	rng = random.Random(seed)
	term = start(cols, 40, home)
	if vi:
		term.action("set -o vi\r", quiet=0.4)
	term.action("\x0c", quiet=0.3)
	prompt = prompt_row(term)
	last = None
	for trial in range(trials):
		term.action("\x0c", quiet=0.15)
		keys = random_keys(rng, vi)
		for key in keys:
			term.action(key, quiet=0.04)
		term.action(mark, quiet=0.1)
		screen = [normalize(line.rstrip()) for line in term.lines()]
		cursor = term.cursor()
		term.action("\r", quiet=0.15)
		term.action("history -w\r", quiet=0.25)
		history = history_lines(home)
		line = history[-2] if len(history) > 1 else ""
		# Una línea que empieza por espacio no entra en el historial
		if mark not in line or line == last:
			continue
		last = line
		rows, _ = expected_layout(prompt + line, cols)
		expected_cursor = expected_cursor_on(prompt + line, len(prompt) + line.index(mark) + 1, cols)
		if screen[:len(rows)] != [normalize(row.rstrip()) for row in rows] or tuple(cursor) != expected_cursor:
			term.close()
			return False, f"secuencia {trial} {keys!r}: se esperaba {rows} con el cursor en {expected_cursor}, hay {screen[:len(rows)]} con el cursor en {cursor}"
	term.close()
	return True, ""


def window_matches(screen, cursor, rows, expected_cursor):
	"""La pantalla muestra filas seguidas de la disposición esperada y el cursor está en su sitio."""
	height = len(screen)
	for first in range(max(1, len(rows))):
		window = rows[first:first + height]
		window += [""] * (height - len(window))
		if screen == window and tuple(cursor) == (expected_cursor[0] - first, expected_cursor[1]):
			return True
	return False


def tall_keys(rng):
	"""Teclas que hacen crecer la línea por encima de la pantalla y la recorren de punta a punta."""
	keys = ["x"]
	for _ in range(rng.randint(4, 14)):
		choice = rng.random()
		if choice < 0.35:
			keys.append("".join(rng.choice("abcdefgh 漢é") for _ in range(rng.randint(5, 40))))
		else:
			keys.append(rng.choice(["\x01", "\x05", "\x1b[D", "\x1b[C", "\x7f", "\x0b", "\x02" * 25, "\x06" * 25, "\x1b[3~"]))
	return keys


def short_screen_matches_buffer(home, seed=7, trials=14):
	"""En una pantalla de 20x5, con líneas más altas que ella, se ve la parte de la línea que contiene el cursor."""
	cols, height, mark = 20, 5, "¤"
	normalize = lambda text: unicodedata.normalize("NFC", text)
	rng = random.Random(seed)
	term = start(cols, height, home)
	term.action("\x0c", quiet=0.3)
	prompt = prompt_row(term)
	last = None
	for trial in range(trials):
		term.action("\x0c", quiet=0.15)
		keys = tall_keys(rng)
		for key in keys:
			term.action(key, quiet=0.04)
		term.action(mark, quiet=0.1)
		screen = [normalize(line.rstrip()) for line in term.lines()]
		cursor = term.cursor()
		term.action("\r", quiet=0.2)
		term.action("history -w\r", quiet=0.25)
		history = history_lines(home)
		line = history[-2] if len(history) > 1 else ""
		if mark not in line or line == last:
			continue
		last = line
		rows, _ = expected_layout(prompt + line, cols)
		rows = [normalize(row.rstrip()) for row in rows]
		expected_cursor = expected_cursor_on(prompt + line, len(prompt) + line.index(mark) + 1, cols)
		if not window_matches(screen, cursor, rows, expected_cursor):
			term.close()
			return False, f"secuencia {trial} {keys!r}: se esperaban filas seguidas de {rows} con el cursor en la fila {expected_cursor[0]}, columna {expected_cursor[1]}; hay {screen} con el cursor en {cursor}"
	term.close()
	return True, ""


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


def screen_rows_text(term):
	"""Filas de la pantalla sin los espacios del final ni las filas vacías de abajo."""
	rows = [row.rstrip() for row in term.lines()]
	while rows and not rows[-1]:
		rows.pop()
	return rows


def expected_screen(lines, cols):
	"""Filas de varias líneas seguidas partidas con el ancho cols, y el cursor al final de la última."""
	rows = []
	for line in lines[:-1]:
		rows += expected_layout(line, cols)[0]
	last, (row, col) = expected_layout(lines[-1], cols)
	cursor = (len(rows) + row, col)
	rows += last
	return [row.rstrip() for row in rows], cursor


def test_redimensionar(home):
	"""Al cambiar el ancho, la línea se repinta entera con el ancho nuevo, sin restos encima, y se sigue pudiendo editar."""
	term = start(40, 12, home)
	term.action("\x0c", quiet=0.3)
	prompt = prompt_row(term)
	line = "echo " + "b" * 70
	term.action(line, quiet=0.3)
	for cols in (30, 50, 25, 60):
		term.resize(cols, 12)
		rows, expected_cursor = expected_screen([prompt + line], cols)
		screen = screen_rows_text(term)
		if screen != rows or term.cursor() != expected_cursor:
			term.close()
			return False, f"con {cols} columnas: {screen} con el cursor en {term.cursor()}; se esperaba {rows} con {expected_cursor}"
	term.action("\x01X", quiet=0.3)
	term.action("\r", quiet=0.4)
	term.action("history -w\r", quiet=0.4)
	term.close()
	history = history_lines(home)
	if "X" + line in history:
		return True, ""
	return False, f"en el historial: {history[-1] if history else '(vacío)'!r}"


def test_redimensionar_recolocando(home):
	"""En un terminal que recoloca el texto al cambiar el ancho, la línea se repinta una vez, sin el prompt repetido ni borrar lo de encima."""
	term = Term([SH42], 40, 12, home, reflow=True)
	term.pump(quiet=0.6)
	term.action("\x0c", quiet=0.3)
	prompt = prompt_row(term)
	term.action("echo uno\r", quiet=0.4)
	term.action("printf abc\r", quiet=0.4)
	line = "echo " + "c" * 70
	term.action(line, quiet=0.3)
	before = [prompt + "echo uno", "uno", prompt + "printf abc"]
	for cols in (30, 50, 25, 60, 33):
		term.resize(cols, 12)
		rows, expected_cursor = expected_screen(before + ["abc" + prompt + line], cols)
		screen = screen_rows_text(term)
		if screen != rows or term.cursor() != expected_cursor:
			term.close()
			return False, f"con {cols} columnas: {screen} con el cursor en {term.cursor()}; se esperaba {rows} con {expected_cursor}"
	# Con el cursor en medio de la línea
	term.action("\x01" + "\x1bf" * 2, quiet=0.3)
	term.resize(45, 12)
	rows, _ = expected_screen(before + ["abc" + prompt + line], 45)
	screen = screen_rows_text(term)
	if screen != rows:
		term.close()
		return False, f"con el cursor en medio: {screen}; se esperaba {rows}"
	term.action("X\r", quiet=0.4)
	term.action("history -w\r", quiet=0.4)
	term.close()
	history = history_lines(home)
	if "echo " + "c" * 70 + "X" in history or any(entry.startswith("echo ") and "X" in entry for entry in history):
		return True, ""
	return False, f"en el historial: {history[-1] if history else '(vacío)'!r}"


def test_redimensionar_arrastrando(home):
	"""Al arrastrar el borde llegan muchos SIGWINCH seguidos: se repinta una sola vez, al acabar."""
	term = Term([SH42], 60, 12, home, reflow=True)
	term.pump(quiet=0.6)
	term.action("\x0c", quiet=0.3)
	prompt = prompt_row(term)
	line = "echo " + "d" * 80
	term.action(line, quiet=0.3)
	reports = term.reports
	for cols in range(59, 30, -2):
		term.resize(cols, 12, quiet=0.01)
	term.pump(quiet=0.4)
	rows, expected_cursor = expected_screen([prompt + line], 31)
	screen = screen_rows_text(term)
	cursor, queries = term.cursor(), term.reports - reports
	term.close(keys="\x03exit\r")
	if queries != 1:
		return False, f"{queries} consultas de la posición del cursor en vez de 1"
	if screen != rows or cursor != expected_cursor:
		return False, f"{screen} con el cursor en {cursor}; se esperaba {rows} con {expected_cursor}"
	return True, ""


def test_kill_int_en_el_prompt(home):
	"""Un SIGINT desde fuera, con kill, cancela la línea como Ctrl+C y deja un prompt nuevo."""
	term = start(80, 24, home)
	prompt = prompt_row(term)
	term.action("echo hola", quiet=0.3)
	row, _ = term.cursor()
	term.kill(signal.SIGINT)
	cancelled = term.lines()[row].rstrip()
	new_row, new_col = term.cursor()
	new_prompt = term.lines()[new_row][:new_col]
	term.action("echo adios\r", quiet=0.4)
	lines = [line.rstrip() for line in term.lines()]
	term.close()
	if not cancelled.endswith("echo hola^C"):
		return False, f"la línea cancelada queda {cancelled!r}"
	if new_row != row + 1 or new_prompt != prompt:
		return False, f"el prompt nuevo está en {(new_row, new_col)}: {new_prompt!r}"
	if "adios" not in lines:
		return False, "la línea siguiente no se ejecuta"
	return True, ""


def test_teclas_antes_de_la_respuesta(home):
	"""Lo escrito antes de que el terminal responda a ESC[6n no se pierde."""
	term = start(80, 24, home)
	# Sin pegado entre corchetes: dos líneas escritas muy deprisa. La segunda llega antes de
	# la respuesta a la consulta del prompt siguiente.
	term.action("echo uno\recho dos\r", quiet=0.5)
	lines = [line.rstrip() for line in term.lines()]
	term.close()
	if "uno" in lines and "dos" in lines and lines.index("uno") < lines.index("dos"):
		return True, ""
	return False, f"pantalla: {[line for line in lines if line]}"


def test_pantalla_baja(home):
	"""Con líneas más altas que la pantalla, siempre se ve la parte de la línea que contiene el cursor."""
	return short_screen_matches_buffer(home)


def completion_line(home, setup, keys, cols=80):
	"""Escribe las órdenes de setup, luego keys, y devuelve las filas con texto y la fila del cursor."""
	term = start(cols, 24, home)
	for command in setup:
		term.action(command + "\r", quiet=0.3)
	term.action("\x0c", quiet=0.3)
	prompt = prompt_row(term)
	term.action(keys, quiet=0.5)
	lines = [line.rstrip() for line in term.lines()]
	row, _ = term.cursor()
	term.close("\x03exit\r")
	return prompt, lines, lines[row]


def make_files(home):
	"""Un directorio con nombres que hay que escapar y un ejecutable propio en bin."""
	base = os.path.join(home, "d")
	os.makedirs(os.path.join(base, "subdir"))
	for name in ("file one.txt", "a=b", "otro.c"):
		open(os.path.join(base, name), "w").close()
	os.makedirs(os.path.join(home, "bin"))
	program = os.path.join(home, "bin", "zzcomando42")
	with open(program, "w") as script:
		script.write("#!/bin/sh\n")
	os.chmod(program, 0o755)
	return base


def test_completar_comando_del_path(home):
	"""Un ejecutable del PATH se completa en posición de comando, con un espacio detrás."""
	make_files(home)
	prompt, _, line = completion_line(home, [f"PATH={home}/bin:/usr/bin:/bin"], "zzcom\t")
	if line == prompt + "zzcomando42":
		return True, ""
	return False, f"la línea queda {line!r}"


def test_cache_de_ordenes(home):
	"""Las órdenes del PATH se guardan por directorio: un ejecutable nuevo, o un fichero al que
	se le da permiso de ejecución, sale en el Tab siguiente aunque el directorio estuviera guardado."""
	bin_dir = os.path.join(home, "bin")
	os.makedirs(bin_dir)
	term = start(80, 24, home)
	# El directorio, con una fecha antigua, para que se guarde
	term.action(f"touch -d 2020-01-01 {bin_dir}; PATH={bin_dir}:/usr/bin:/bin\r", quiet=0.3)
	steps = [
		("zzq\t", "zzq"),
		(f"\x15printf '' > {bin_dir}/zzqfoo; chmod +x {bin_dir}/zzqfoo\r", None),
		("zzq\t", "zzqfoo"),
		(f"\x15printf '' > {bin_dir}/zzqbar; touch -d 2020-01-01 {bin_dir}\r", None),
		("zzqb\t", "zzqb"),
		(f"\x15chmod +x {bin_dir}/zzqbar\r", None),
		("zzqb\t", "zzqbar"),
		("\x15\t\t", None),
	]
	for keys, expected in steps:
		if expected is None:
			term.action(keys, quiet=0.3)
			continue
		term.action("\x0c", quiet=0.3)
		prompt = prompt_row(term)
		term.action(keys, quiet=0.5)
		row, _ = term.cursor()
		line = term.lines()[row].rstrip()
		if line.rstrip() != (prompt + expected).rstrip():
			term.close("\x03exit\r")
			return False, f"con {keys!r}, la línea queda {line!r}"
	# Tab Tab con la línea vacía pregunta si listar todas, y la n vuelve al prompt
	asked = any("Display all" in row for row in term.lines())
	term.action("n", quiet=0.3)
	term.close("\x03exit\r")
	if asked:
		return True, ""
	return False, "Tab Tab con la línea vacía no pregunta si listar todas las órdenes"


def test_completar_builtin(home):
	"""Un builtin se completa en posición de comando, también detrás de ;."""
	prompt, _, line = completion_line(home, [], "echo hola; unali\t")
	if line == prompt + "echo hola; unalias":
		return True, ""
	return False, f"la línea queda {line!r}"


def test_completar_contextual(home):
	"""Con ls dir/ y dos Tab solo se listan los ficheros de dir, en columnas."""
	base = make_files(home)
	prompt, lines, line = completion_line(home, [], f"ls {base}/\t\t")
	listing = [entry for row in lines for entry in re.split(r"\s{2,}", row) if entry]
	expected = ["a=b", "file one.txt", "otro.c", "subdir/"]
	if all(name in listing for name in expected) and line == prompt + f"ls {base}/" and "zzcomando42" not in listing:
		return True, ""
	return False, f"pantalla: {[row for row in lines if row]}"


def test_completar_variables(home):
	"""Detrás de ${ se ofrece una variable recién asignada, y deja de ofrecerse tras unset."""
	prompt, _, line = completion_line(home, ["abcvar42=def"], "echo ${abcv\t")
	if line != prompt + "echo ${abcvar42}":
		return False, f"con la variable, la línea queda {line!r}"
	prompt, _, line = completion_line(home, ["abcvar42=def", "unset abcvar42"], "echo ${abcv\t")
	if line != prompt + "echo ${abcv":
		return False, f"tras unset, la línea queda {line!r}"
	return True, ""


def test_completar_con_comillas(home):
	"""Los nombres especiales se escapan con \\, y con una comilla abierta se cierra al final."""
	base = make_files(home)
	checks = [
		(f"cd {base}\rls fil\t", "ls file\\ one.txt"),
		(f"cd {base}\rls a\t", "ls a\\=b"),
		(f"cd {base}\rls \"fil\t", 'ls "file one.txt"'),
		(f"cd {base}\rls \"subd\t", 'ls "subdir/'),
		(f"cd {base}\rsubd\t", "subdir/"),
		(f"cd {base}\rX=subd\t", "X=subdir/"),
	]
	for keys, expected in checks:
		prompt, _, line = completion_line(home, [], keys)
		if line != prompt + expected:
			return False, f"{keys!r}: la línea queda {line!r}, se esperaba {expected!r}"
	return True, ""


def test_completar_escapes_como_bash(home):
	"""Un nombre solo se escapa si tiene algún carácter que lo pida, y entonces llevan \\ los
	especiales del shell, los de COMP_WORDBREAKS y # al principio, como bash_quote_filename."""
	d = os.path.join(home, "esc")
	os.mkdir(d)
	names = {"mm#n": "mm#n", "gg~h": "gg~h", "kk}l": "kk}l", "qq,r": "qq,r", "aa b}c": "aa\\ b\\}c",
			"bb b,c": "bb\\ b\\,c", "cc b^c": "cc\\ b\\^c", "ee@c": "ee\\@c", "ff:c": "ff\\:c", "#h": "\\#h"}
	for name in names:
		open(os.path.join(d, name), "w").close()
	for name, expected in names.items():
		prompt, _, line = completion_line(home, [f"cd {d}"], ": " + name[:2] + "\t")
		if line != prompt + ": " + expected:
			return False, f"{name!r}: la línea queda {line!r}, se esperaba {expected!r}"
	prompt, _, line = completion_line(home, [f"cd {d}", "shopt -u hostcomplete"], ": ee\t")
	if line != prompt + ": ee@c":
		return False, f"sin hostcomplete, la línea queda {line!r}"
	return True, ""


def test_direxpand_dirspell(home):
	"""direxpand: un directorio con $ se sustituye por el expandido, absoluto y escapado; ~ se
	queda. dirspell, solo con direxpand, corrige un directorio que no existe. Como bash."""
	os.makedirs(os.path.join(home, "dir uno", "sub dos"))
	os.makedirs(os.path.join(home, "docs", "notas"))
	setup = [f"cd {home}", 'D="$HOME/dir uno"', "E=docs"]
	checks = [
		([], "ls $E/no\t", "ls $E/notas/"),
		(["shopt -s direxpand"], "ls $E/no\t", f"ls {home}/docs/notas/"),
		(["shopt -s direxpand"], "ls $D/su\t", f"ls {home}/dir\\ uno/sub\\ dos/"),
		(["shopt -s direxpand"], "ls ~/do\t", "ls ~/docs/"),
		(["shopt -s dirspell"], "ls dosc/no\t", "ls dosc/no"),
		(["shopt -s direxpand dirspell"], "ls dosc/no\t", f"ls {home}/docs/notas/"),
		(["shopt -s direxpand dirspell"], "ls $(echo docs)/no\t", "ls $(echo docs)/no"),
	]
	for extra, keys, expected in checks:
		prompt, _, line = completion_line(home, setup + extra, keys, cols=160)
		if line != prompt + expected:
			return False, f"{extra} {keys!r}: la línea queda {line!r}, se esperaba {expected!r}"
	return True, ""


def test_hostcomplete(home):
	"""hostcomplete: tras una @ sin comillas al principio de la palabra o detrás de otro separador,
	Tab completa máquinas de HOSTFILE con su @, también en posición de comando, como bash. Si no
	hay ninguna, se completa la palabra entera (bash solo busca ficheros con lo de detrás de la @)."""
	hosts = os.path.join(home, "hosts")
	with open(hosts, "w") as out:
		out.write("127.0.0.1 localhost loc2\n10.1.1.1 alfa.dom alfa\n  beta # gamma\n")
	d = os.path.join(home, "f")
	os.mkdir(d)
	for name in ("@alfa_file", "u@lo_file"):
		open(os.path.join(d, name), "w").close()
	setup = [f"HOSTFILE={hosts}", f"cd {d}"]
	checks = [
		([], "ssh u@lo\t", "ssh u@loc"),
		([], "echo @be\t", "echo @beta "),
		([], "@be\t", "@beta "),
		([], "ls @alf\t", "ls @alfa"),
		([], "ssh a=b@alfa.\t", "ssh a=b@alfa.dom "),
		([], "ssh u@@be\t", "ssh u@@beta "),
		([], "ssh \"u@lo\t", 'ssh "u@lo_file" '),
		([], "ls @alfa_\t", "ls \\@alfa_file "),
		([], "ls u@lo_\t", "ls u\\@lo_file "),
		(["shopt -u hostcomplete"], "ssh @be\t", "ssh @be"),
	]
	for extra, keys, expected in checks:
		prompt, _, line = completion_line(home, setup + extra, keys)
		if line != prompt + expected.rstrip():
			return False, f"{extra} {keys!r}: la línea queda {line!r}, se esperaba {expected!r}"
	prompt, lines, line = completion_line(home, setup, "ssh @\t\t")
	listing = [entry for row in lines for entry in re.split(r"\s{2,}", row) if entry]
	if sorted(set(listing) - {prompt + "ssh @"}) != ["@alfa", "@alfa.dom", "@beta", "@loc2", "@localhost"]:
		return False, f"lista: {[row for row in lines if row]}"
	return True, ""


def test_no_empty_cmd_completion(home):
	"""no_empty_cmd_completion: Tab no completa el nombre de una orden vacío (línea vacía, tras ; o
	( o $( ), pero sí uno empezado y los argumentos. complete -E solo en la línea vacía y -I en
	cualquier otra primera palabra, también vacía. Como bash."""
	base = make_files(home)
	option = ["shopt -s no_empty_cmd_completion", f"cd {base}"]
	checks = [
		(option, "\t\t", ""),
		(option, "echo a; \t\t", "echo a;"),
		(option, "echo $(\t\t", "echo $("),
		(option, "unali\t", "unalias "),
		(option, "ls su\t", "ls subdir/"),
		(option + ["complete -E -W 'e1 e2'"], "\t", "e"),
		(["complete -I -W 'i1 i2'"], "echo; \t", "echo; i"),
		(["complete -I -W 'i1 i2'", "complete -E -W 'e1 e2'"], "\t", "e"),
		(["complete -I -W 'i1 i2'", "complete -E -W 'e1 e2'"], " \t", " i"),
		(["complete -I -W 'i1 i2'", "complete -E -W 'e1 e2'"], "(\t", "(i"),
	]
	for setup, keys, expected in checks:
		prompt, lines, line = completion_line(home, setup, keys)
		if line != (prompt + expected).rstrip() or len([row for row in lines if row]) != 1:
			return False, f"{setup} {keys!r}: pantalla {[row for row in lines if row]}, se esperaba {expected!r}"
	return True, ""


def test_fignore(home):
	"""FIGNORE: Tab no ofrece los ficheros, directorios ni órdenes que acaban en uno de sus sufijos
	(más largos que él), y la parte común sale de los que quedan. Si todos se ignoran, sin
	force_fignore se ofrecen igual. Con complete, solo con -o filenames o -o default. Como bash."""
	d = os.path.join(home, "fi")
	os.makedirs(os.path.join(d, "d.o"))
	for name in ("a.c", "a.o", "b.o", "xa1.c", "xa2.c", "x.o", ".o", "zz.o", "zz.ox"):
		open(os.path.join(d, name), "w").close()
	base = [f"cd {d}", "FIGNORE=.o:ias"]
	unforced = base + ["shopt -u force_fignore"]
	spec = base + ["complete -o filenames -W 'q.o q.c' cf", "complete -W 'w.o w.c' cw", "complete -o default -W '' cd2"]
	checks = [
		(base, "ls a\t", "ls a.c "),
		(base, "ls b\t", "ls b"),
		(base, "ls x\t", "ls xa"),
		(base, "ls d\t", "ls d"),
		(base, "ls zz\t", "ls zz.ox "),
		(base, "ls .\t\t", "ls ."),
		(base, "unal\t", "unal"),
		(unforced, "ls b\t", "ls b.o "),
		(unforced, "ls d\t", "ls d.o/"),
		(unforced, "unal\t", "unalias "),
		(unforced, "ls zz\t", "ls zz.ox "),
		(spec, "cf q\t", "cf q.c "),
		(spec, "cw w\t", "cw w."),
		(spec, "cd2 a\t", "cd2 a.c "),
	]
	for setup, keys, expected in checks:
		prompt, lines, line = completion_line(home, setup, keys)
		if line != (prompt + expected).rstrip():
			return False, f"{setup[1:]} {keys!r}: la línea queda {line!r}, se esperaba {expected!r}"
		if keys == "ls .\t\t" and not any(".o" in row.split() for row in lines):
			return False, f".o es tan largo como el sufijo y no se ignora: {[row for row in lines if row]}"
	return True, ""


def test_segundo_tab_lista(home):
	"""Con un Tab que completa solo una parte, el siguiente ya lista las opciones (readline pita y
	espera a un tercero; docs/manual/paginas/mejoras.md)."""
	d = os.path.join(home, "st")
	os.mkdir(d)
	for name in ("xa1.c", "xa2.c"):
		open(os.path.join(d, name), "w").close()
	prompt, lines, line = completion_line(home, [f"cd {d}"], "ls x\t\t")
	listing = [entry for row in lines for entry in re.split(r"\s{2,}", row) if entry]
	if line == prompt + "ls xa" and "xa1.c" in listing and "xa2.c" in listing:
		return True, ""
	return False, f"pantalla: {[row for row in lines if row]}"


def test_ordenes_y_directorios(home):
	"""En posición de comando, los directorios del actual solo se ofrecen si no hay ninguna orden,
	como bash; una orden que se llama como un directorio se completa igual (docs/manual/paginas/mejoras.md)."""
	d = os.path.join(home, "od")
	for name in ("unalias", "unalx", "zzdir", "kkd1", "kkd2"):
		os.makedirs(os.path.join(d, name))
	setup = [f"cd {d}", "zzcmd() { :; }"]
	checks = [("zz\t", "zzcmd "), ("zzd\t", "zzdir/"), ("unali\t", "unalias "), ("kk\t", "kkd")]
	for keys, expected in checks:
		prompt, _, line = completion_line(home, setup, keys)
		if line != (prompt + expected).rstrip():
			return False, f"{keys!r}: la línea queda {line!r}, se esperaba {expected!r}"
	return True, ""


def test_ficheros_ocultos(home):
	"""Sin prefijo también se ofrecen los ficheros ocultos, salvo . y .., como readline con
	match-hidden-files; con un punto delante, también . y .."""
	for path in ("h1/.dd", "h1/vis", "h2"):
		os.makedirs(os.path.join(home, path))
	for name in ("h1/.a", "h1/b", "h2/.solo"):
		open(os.path.join(home, name), "w").close()
	prompt, lines, line = completion_line(home, [f"cd {home}"], "ls h1/\t\t")
	listing = [entry for row in lines for entry in re.split(r"\s{2,}", row) if entry]
	if not all(name in listing for name in (".a", ".dd/", "b", "vis/")) or "./" in listing:
		return False, f"lista de h1/: {[row for row in lines if row]}"
	prompt, _, line = completion_line(home, [f"cd {home}"], "ls h2/\t")
	if line != prompt + "ls h2/.solo":
		return False, f"ls h2/: la línea queda {line!r}"
	return True, ""


def test_completar_programable(home):
	"""complete como bash: -F con COMPREPLY, -W, -o nospace y filenames, -D, -E y compopt dentro de
	la función. Una orden sin especificación se completa como siempre."""
	base = make_files(home)
	setup = [
		f"cd {base}",
		'f() { COMPREPLY=($(compgen -W "uno dos tres" -- "$2")); }',
		"complete -F f cmd",
		"complete -W 'alfa beta' -o nospace x2",
		"h() { COMPREPLY=(subdir); }",
		"complete -o filenames -F h x3",
		"k() { compopt -o nospace; COMPREPLY=(kk); }",
		"complete -F k x4",
	]
	checks = [
		("cmd d\t", "cmd dos"),
		("cmd t\t", "cmd tres"),
		("x2 al\t", "x2 alfa"),
		("x3 \t", "x3 subdir/"),
		("x4 \t", "x4 kk"),
		("ls fil\t", "ls file\\ one.txt"),
	]
	for keys, expected in checks:
		prompt, _, line = completion_line(home, setup, keys)
		if line != prompt + expected:
			return False, f"{keys!r}: la línea queda {line!r}, se esperaba {expected!r}"
	prompt, _, line = completion_line(home, setup + ["complete -D -W defecto", "complete -E -W vacio"], "otro d\t")
	if line != prompt + "otro defecto":
		return False, f"-D: la línea queda {line!r}"
	prompt, _, line = completion_line(home, setup + ["complete -E -W vacio"], "\t")
	if line != prompt + "vacio":
		return False, f"-E: la línea queda {line!r}"
	# Una función de -D que carga la especificación y devuelve 124, como bash-completion
	loader = setup + ["_carga() { complete -W cargado \"$1\"; return 124; }", "complete -D -F _carga"]
	prompt, _, line = completion_line(home, loader, "nueva c\t")
	if line != prompt + "nueva cargado":
		return False, f"124: la línea queda {line!r}"
	prompt, lines, line = completion_line(home, setup, "cmd \t\t")
	if not any("dos" in row and "tres" in row and "uno" in row for row in lines):
		return False, f"listado: {[row for row in lines if row]}"
	return True, ""


def test_progcomp(home):
	"""progcomp desactivada no usa las especificaciones de complete; con progcomp_alias, un alias
	sin especificación usa la de la primera palabra de su valor, con la línea rehecha en
	COMP_WORDS y COMP_LINE, como bash. Un alias que empieza por su propio nombre no da vueltas."""
	out = os.path.join(home, "comp.txt")
	setup = [
		f'g() {{ echo "$1|$2|$3|${{COMP_WORDS[*]}}|$COMP_CWORD|$COMP_LINE|$COMP_POINT" > {out}; COMPREPLY=(zz); }}',
		"complete -F g real", "alias al='real -x'", "alias a2='al'", "alias self='self -y'",
	]
	prompt, _, line = completion_line(home, setup + ["shopt -u progcomp"], "real q\t")
	if line != prompt + "real q":
		return False, f"sin progcomp, la línea queda {line!r}"
	completion_line(home, setup, "al b\t")
	if os.path.exists(out):
		return False, "sin progcomp_alias, se llama a la función del alias"
	for keys in ("al b\t", "a2 b\t"):
		prompt, _, line = completion_line(home, setup + ["shopt -s progcomp_alias"], keys)
		if line != prompt + keys.split()[0] + " zz":
			return False, f"{keys!r}: la línea queda {line!r}"
		with open(out) as result:
			got = result.read().strip()
		if got != "real|b|-x|real -x b|2|real -x b|9":
			return False, f"{keys!r}: la función recibe {got!r}"
	os.remove(out)
	prompt, lines, line = completion_line(home, setup + ["shopt -s progcomp_alias"], "self d\t")
	if os.path.exists(out) or any("warning" in row for row in lines):
		return False, f"self: la línea queda {line!r}"
	return True, ""


def test_completar_variables_comp(home):
	"""La función de -F recibe la orden, la palabra y la anterior, y COMP_WORDS, COMP_CWORD,
	COMP_LINE y COMP_POINT de la orden del cursor, como bash; al acabar ya no existen."""
	out = os.path.join(home, "comp.txt")
	setup = [
		f'g() {{ echo "${{#COMP_WORDS[@]}}|$COMP_CWORD|${{COMP_WORDS[*]}}|$COMP_LINE|$COMP_POINT|$COMP_TYPE|$COMP_KEY|$1|$2|$3" > {out}; }}',
		"complete -F g cmd2",
	]
	completion_line(home, setup, "echo x; cmd2 a=b c\t")
	with open(out) as result:
		got = result.read().strip()
	if got != "5|4|cmd2 a = b c|cmd2 a=b c|10|9|9|cmd2|c|b":
		return False, f"variables: {got!r}"
	# Lo que da bash en el mismo terminal
	checks = [
		('cmd2 "uno dos" \t', '3|2|cmd2 "uno dos" |cmd2 "uno dos" |15|9|9|cmd2||"uno dos"'),
		("  cmd2 x\t", "2|1|cmd2 x|cmd2 x|6|9|9|cmd2|x|cmd2"),
		("cmd2 'a b\t", "2|1|cmd2 'a b|cmd2 'a b|9|9|9|cmd2|a b|cmd2"),
		("cmd2 a\\ b\t", "2|1|cmd2 a\\ b|cmd2 a\\ b|9|9|9|cmd2|a\\ b|cmd2"),
		("(cmd2 z\t", "2|1|cmd2 z|cmd2 z|6|9|9|cmd2|z|cmd2"),
		("cmd2 p | cmd2 q\t", "2|1|cmd2 q|cmd2 q|6|9|9|cmd2|q|cmd2"),
	]
	for keys, expected in checks:
		os.remove(out)
		completion_line(home, setup, keys)
		with open(out) as result:
			got = result.read().strip()
		if got != expected:
			return False, f"{keys!r}: {got!r}, se esperaba {expected!r}"
	return True, ""


def test_completar_comodines(home):
	"""Una palabra con comodines se completa como en bash: con una ruta la sustituye entera y con
	varias el segundo Tab las lista. Con comillas no se completa, y no se añade un espacio si ya hay uno."""
	base = make_files(home)
	checks = [
		(f"cd {base}\rls *.c\t", "ls otro.c"),
		(f"cd {base}\rls su*\t", "ls subdir/"),
		(f"cd {base}\rls *one*\t", "ls file\\ one.txt"),
		(f"cd {base}\rls *.c x\x02\x02\t", "ls otro.c x"),
		(f"cd {base}\rls \"o\"*\t", 'ls "o"*'),
		(f"cd {base}\rls \\*.c\t", "ls \\*.c"),
	]
	for keys, expected in checks:
		prompt, _, line = completion_line(home, [], keys)
		if line != prompt + expected:
			return False, f"{keys!r}: la línea queda {line!r}, se esperaba {expected!r}"

	prompt, lines, line = completion_line(home, [], f"cd {base}\rls *t*\t\t")
	listing = [entry for row in lines for entry in re.split(r"\s{2,}", row) if entry]
	if line != prompt + "ls *t*" or "file one.txt" not in listing or "otro.c" not in listing:
		return False, f"con varias: pantalla {[row for row in lines if row]}"
	return True, ""


def test_historial_varias_lineas(home):
	"""Una orden de varias líneas entra en el historial como bash: una entrada, con las líneas unidas por ;."""
	term = start(80, 24, home)
	# : y no cat: la orden se ejecuta y un comando que leyera stdin se quedaría con las teclas
	for keys in ("if true\r", "then echo a\r", "fi\r", ": <<E &&\r", "x\r", "E\r", "echo y\r", "echo a\\\r", "b\r"):
		term.action(keys, quiet=0.3)
	term.close()
	history = history_lines(home)
	expected = ["if true; then echo a; fi", ": <<E &&\nx\nE\n echo y", "echo ab", "exit"]
	if history[-4:] == expected:
		return True, ""
	return False, f"historial {history!r}"


def test_indice_varias_lineas(home):
	"""Un índice de asignación partido en dos líneas pide la segunda con PS2 y entra en el historial con su salto de línea:
	bash lo une con ; (a[1; + 1]=x), que al repetirlo es otra orden (docs/manual/paginas/mejoras.md)."""
	term = start(80, 24, home)
	for keys in ("PS2='> '\r", "a[1\r", "+ 1]=x; declare -p a\r", "b=([2\r", "]=y); declare -p b\r"):
		term.action(keys, quiet=0.3)
	screen = "\n".join(line.rstrip() for line in term.lines())
	term.close()
	history = history_lines(home)
	expected = ["a[1\n+ 1]=x; declare -p a", "b=([2\n]=y); declare -p b", "exit"]
	if history[-3:] != expected:
		return False, f"historial {history!r}"
	if "\n> + 1]=x" not in screen or 'declare -a a=([2]="x")' not in screen or 'declare -a b=([2]="y")' not in screen:
		return False, f"pantalla:\n{screen}"
	return True, ""


def test_exclamacion_sin_historial(home):
	"""Los ! que son del shell no se expanden como historial, como en bash: [!a], !=, !(...) con extglob, $! y ${!x}."""
	term = start(100, 30, home)
	os.makedirs(os.path.join(home, "g"))
	for name in ("a1", "b1", "bb"):
		open(os.path.join(home, "g", name), "w").close()
	lines = ("cd ~/g", "echo [!a]*", "[ a != b ] && echo distintos", "echo x!=y", "shopt -s extglob",
		"echo !(a1)", "x=BASH_VERSION; echo ${!x} | wc -l", "echo ![a]")
	for keys in lines:
		term.action(keys + "\r", quiet=0.3)
	screen = "\n".join(line.rstrip() for line in term.lines())
	term.close()
	expected = ["b1 bb", "distintos", "x!=y", "1", "![a]: event not found"]
	missing = [text for text in expected if text not in screen]
	if not missing and screen.count("event not found") == 1 and screen.count("\nb1 bb") == 2:
		return True, ""
	return False, f"falta {missing!r} en la pantalla:\n{screen}"


def test_busqueda_cancelada(home):
	"""Ctrl+R, un texto que coincide y Ctrl+G devuelven la línea de antes, sin restos de la coincidencia."""
	term = start(80, 24, home)
	term.action("echo dos\r", quiet=0.3)
	term.action("\x0c", quiet=0.3)
	results = []
	for before in ("", "abc"):
		term.action(before, quiet=0.2)
		term.action("\x12", quiet=0.2)
		term.action("dos", quiet=0.2)
		term.action("\x07", quiet=0.3)
		row, col = term.cursor()
		line = term.lines()[row]
		results.append((line[:col], line[col:].strip()))
		# Ctrl+A y Ctrl+K vacían la línea: si se hubiera quedado con la longitud de "echo dos",
		# Enter ejecutaría los bytes de detrás
		term.action("\x01\x0b", quiet=0.2)
	term.action("echo fin\r", quiet=0.4)
	screen = "\n".join(line.rstrip() for line in term.lines())
	term.close()
	if results[1][0] == results[0][0] + "abc" and not results[0][1] and not results[1][1] and "^@" not in screen:
		return True, ""
	return False, f"líneas tras Ctrl+G: {results!r}; pantalla:\n{screen}"


def test_evento_que_falla_tras_otro(home):
	"""Una línea con una expansión que funciona y otra que falla da «event not found» y el shell sigue vivo."""
	term = start(80, 24, home)
	term.action("echo uno\r", quiet=0.3)
	term.action("echo !! !99999\r", quiet=0.4)
	term.action("echo vivo\r", quiet=0.4)
	screen = "\n".join(line.rstrip() for line in term.lines())
	term.close()
	if "!99999: event not found" in screen and "\nvivo" in screen:
		return True, ""
	return False, f"pantalla:\n{screen}"


def test_historial_pegado(home):
	"""Un pegado con varias órdenes da una entrada para cada una, también si la última sigue con PS2."""
	term = start(80, 24, home)
	# Lo pegado se queda en la línea; fi se escribe detrás y Enter la acepta entera
	term.paste("echo uno\rif true\rthen echo dos\r")
	term.action("fi\r", quiet=0.4)
	term.close()
	history = history_lines(home)
	if history[-3:] == ["echo uno", "if true; then echo dos; fi", "exit"]:
		return True, ""
	return False, f"historial {history!r}"


def output_after_paste(term, first):
	"""Las filas de la pantalla que siguen al eco del pegado, que acaba en la fila de <first>."""
	lines = [line.rstrip() for line in term.lines()]
	start = max(index for index, line in enumerate(lines) if line.endswith(first))
	return [line for line in lines[start + 1:] if line]


def test_expansion_historial_pegado(home):
	"""En un pegado, cada línea se expande al llegar a ella, como en bash: !! es la orden de antes y un evento que falla descarta solo su línea."""
	term = start(80, 24, home)
	term.action("echo antes\r", quiet=0.3)
	term.paste("echo uno\recho dos\r!!\r!99999\recho tres")
	term.action("\r", quiet=0.6)
	output = output_after_paste(term, "echo tres")
	term.close()
	expected = ["uno", "dos", "echo dos", "dos", "42sh: !99999: event not found", "tres"]
	history = history_lines(home)
	if output[:6] == expected and history[-5:] == ["echo uno", "echo dos", "echo dos", "echo tres", "exit"]:
		return True, ""
	return False, f"salida {output!r}, historial {history!r}"


def test_expansion_historial_pegado_comillas(home):
	"""Una línea de un pegado que empieza dentro de comillas simples no se expande; dentro de dobles, sí."""
	term = start(80, 24, home)
	term.action("echo antes\r", quiet=0.3)
	term.paste("echo 'a\r!!'\recho \"b\r!!\"")
	term.action("\r", quiet=0.6)
	output = output_after_paste(term, "!!\"")
	term.close()
	expected = ["a", "!!", "echo 'a", "!!'\"", "b", "echo 'a", "!!'"]
	if output[:7] == expected:
		return True, ""
	return False, f"salida {output!r}"


def test_pegado_sigue_tras_error(home):
	"""Un error de sintaxis o Ctrl+C sobre el trabajo en primer plano descartan el resto de su línea, y el pegado sigue con la siguiente."""
	term = start(80, 24, home)
	term.paste("echo a; fi; echo b\recho $?")
	term.action("\r", quiet=0.6)
	output = output_after_paste(term, "echo $?")
	term.paste("sleep 3; echo no\recho sigue")
	term.action("\r", quiet=0.5)
	term.action("\x03", quiet=0.8)
	term.action("echo $?\r", quiet=0.4)
	screen = "\n".join(line.rstrip() for line in term.lines())
	term.close()
	if output[:2] == ["42sh: syntax error near unexpected token `fi'", "2"] and "\nsigue\n" in screen and "\nno\n" not in screen:
		return True, ""
	return False, f"salida {output!r}; pantalla:\n{screen}"


def test_pegado_histverify(home):
	"""Con histverify, la línea expandida de un pegado se deja para el siguiente prompt y el pegado sigue."""
	term = start(80, 24, home)
	term.action("shopt -s histverify\r", quiet=0.3)
	term.paste("echo uno\r!!\recho tres")
	term.action("\r", quiet=0.6)
	output = output_after_paste(term, "echo tres")
	row, col = term.cursor()
	line = term.lines()[row][:col]
	term.close()
	if output[:2] == ["uno", "tres"] and line.endswith("> echo uno"):
		return True, ""
	return False, f"salida {output!r}, línea {line!r}"


def test_historial_lithist(home):
	"""Con shopt -s lithist, la entrada conserva los saltos de línea."""
	term = start(80, 24, home)
	for keys in ("shopt -s lithist\r", "if true\r", "then echo a\r", "fi\r"):
		term.action(keys, quiet=0.3)
	term.close()
	history = history_lines(home)
	if history[-2:] == ["if true\nthen echo a\nfi", "exit"]:
		return True, ""
	return False, f"historial {history!r}"


def test_ctrl_c_en_ps2(home):
	"""Ctrl+C en PS2 cancela la orden, que entra en el historial a medias, y vuelve a PS1."""
	term = start(80, 24, home)
	prompt = prompt_row(term)
	term.action("if true\r", quiet=0.3)
	term.action("then echo a\r", quiet=0.3)
	term.action("\x03", quiet=0.4)
	new_prompt = prompt_row(term)
	term.close()
	history = history_lines(home)
	if new_prompt != prompt:
		return False, f"tras Ctrl+C el prompt es {new_prompt!r}"
	if history[-2:] != ["if true; then echo a", "exit"]:
		return False, f"historial {history!r}"
	return True, ""


def test_ctrl_d_en_ps2(home):
	"""Ctrl+D en PS2 da el error de fin de entrada y sale con código 2, como bash."""
	term = start(80, 24, home)
	term.action("if true\r", quiet=0.3)
	term.action("\x04", quiet=0.6)
	text = term.text()
	status = term.poll()
	term.close()
	if "syntax error: unexpected end of file" not in text:
		return False, "no aparece el error de fin de entrada"
	if status != 2:
		return False, f"código de salida {status!r}"
	if history_lines(home)[-1:] != ["if true"]:
		return False, f"historial {history_lines(home)!r}"
	return True, ""


def test_ignoreeof(home):
	"""Con set -o ignoreeof, Ctrl+D no sale: avisa, también en PS2, y el shell sigue."""
	term = start(80, 24, home)
	term.action("set -o ignoreeof\r", quiet=0.3)
	term.action("\x04", quiet=0.4)
	term.action("if true\r", quiet=0.3)
	term.action("\x04", quiet=0.4)
	term.action("echo vivo\r", quiet=0.4)
	lines = [line.rstrip() for line in term.lines()]
	alive = term.poll() is None
	term.close()
	warnings = lines.count('Use "exit" to leave the shell.')
	if not alive:
		return False, "el shell ha salido"
	if warnings != 2 or "vivo" not in lines:
		return False, f"pantalla: {[line for line in lines if line]}"
	return True, ""


def test_sigterm_interactivo(home):
	"""En modo interactivo SIGTERM se ignora, como en bash."""
	term = start(80, 24, home)
	term.kill(signal.SIGTERM)
	term.action("echo vivo\r", quiet=0.4)
	lines = [line.rstrip() for line in term.lines()]
	alive = term.poll() is None
	term.close()
	if alive and "vivo" in lines:
		return True, ""
	return False, "el shell no sigue vivo tras SIGTERM"


def test_aviso_heredoc_con_linea_de_sesion(home):
	"""Los avisos cuentan las líneas de toda la sesión, como bash."""
	term = start(80, 24, home)
	for keys in ("\r", "true\r", ": <<EOF\r", "x\r", "\x04"):
		term.action(keys, quiet=0.3)
	text = term.text()
	term.close()
	if "here-document at line 3 delimited by end-of-file" in text:
		return True, ""
	return False, "el aviso no dice line 3"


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


def test_pantalla_coincide_emacs(home):
	"""Con teclas al azar en modo emacs, la pantalla muestra siempre el buffer y el cursor en su sitio."""
	return screen_matches_buffer(home, vi=False)


def test_pantalla_coincide_vi(home):
	"""Con teclas al azar en modo vi, la pantalla muestra siempre el buffer y el cursor en su sitio."""
	return screen_matches_buffer(home, vi=True)


# Operadores de vi: (texto tras "echo ", teclas en modo comando, línea resultante). Los
# resultados son los de bash 5.2, salvo cw sobre una palabra con caracteres no ASCII, que en
# bash solo cambia la primera letra (docs/manual/paginas/mejoras.md). Tras ESC el cursor está en el último
# carácter; 0 lo lleva a la e de echo
VI_OPERATORS = [
	('uno dos tres', '0dw', 'uno dos tres'),
	('uno dos tres', '0d2w', 'dos tres'),
	('uno dos tres', '02dw', 'dos tres'),
	('uno dos tres', '0wdw', 'echo dos tres'),
	('uno dos tres', '0wwdw', 'echo uno tres'),
	('uno dos tres', '0de', ' uno dos tres'),
	('uno dos tres', '0d2e', ' dos tres'),
	('uno dos tres', 'db', 'echo uno dos s'),
	('uno dos tres', 'd2b', 'echo uno s'),
	('uno dos tres', 'dB', 'echo uno dos s'),
	('uno.dos tres', '0dW', 'uno.dos tres'),
	('uno.dos tres', '0dw', 'uno.dos tres'),
	('uno dos tres', 'd0', 's'),
	('uno dos tres', '0wd$', 'echo '),
	('uno dos tres', '0wwd^', 'dos tres'),
	('  uno dos', '$d^', 's'),
	('uno dos tres', '0d5|', ' uno dos tres'),
	('uno dos tres', '0fdd|', 'dos tres'),
	('uno dos tres', '0dfs', ' tres'),
	('uno dos tres', '0dts', 's tres'),
	('uno dos tres', 'dFo', 'echo uno ds'),
	('uno dos tres', 'dTo', 'echo uno dos'),
	('uno dos tres', '0fod;', 'ech dos tres'),
	('uno dos tres', '$Fod,', 'echo uno dos tres'),
	('uno dos tres', '0dl', 'cho uno dos tres'),
	('uno dos tres', '0d3l', 'o uno dos tres'),
	('uno dos tres', 'dh', 'echo uno dos trs'),
	('uno dos tres', 'd2h', 'echo uno dos ts'),
	('uno dos tres', '0d ', 'cho uno dos tres'),
	('uno dos tres', 'dd', ''),
	('uno dos tres', '0cwXX', 'XX uno dos tres'),
	('uno dos tres', '0c2wXX', 'XX dos tres'),
	('uno dos tres', '0wcwXX', 'echo XX dos tres'),
	('uno  dos', '0llcwXX', 'ecXX uno  dos'),
	('uno dos tres', '0ceXX', 'XX uno dos tres'),
	('uno dos tres', 'cbXX', 'echo uno dos XXs'),
	('uno dos tres', 'c0XX', 'XXs'),
	('uno dos tres', '0wc$XX', 'echo XX'),
	('uno dos tres', 'ccXX', 'XX'),
	('uno dos tres', '0wcfsXX', 'echo XX tres'),
	('uno dos tres', '0ctsXX', 'XXs tres'),
	('uno dos tres', '0ywP', 'echo echo uno dos tres'),
	('uno dos tres', '0wyeP', 'echo unouno dos tres'),
	('uno dos tres', 'ybP', 'echo uno dos tretres'),
	('uno dos tres', '0y$P', 'echo uno dos tresecho uno dos tres'),
	('uno dos tres', 'yyP', 'echo uno dos treecho uno dos tress'),
	('uno dos tres', '0dwP', 'echo uno dos tres'),
	('uno dos tres', '0dwwp', 'uno decho os tres'),
	('uno dos tres', '0wy2wP', 'echo uno dos uno dos tres'),
	('uno dos tres', '0dwu', 'echo uno dos tres'),
	('uno dos tres', '0cwXX\x1bu', 'echo uno dos tres'),
	('uno dos tres', '0d\x1bx', 'cho uno dos tres'),
	('añó ñú dos', '0dw', 'añó ñú dos'),
	('añó ñú dos', '0de', ' añó ñú dos'),
	('añó ñú dos', '0dfú', ' dos'),
	('añó ñú dos', '0wcwXX', 'echo XX ñú dos'),
	('a', 'dw', 'echo '),
	('a', 'de', 'echo '),
	('uno', '0dw', 'uno'),
	('uno ', '0dw', 'uno '),
	('uno dos', '$dw', 'echo uno do'),
	('uno dos', '$de', 'echo uno do'),
	('uno dos tres', '0d9w', ''),
	('uno dos tres', '0dzx', 'cho uno dos tres'),
]


def check_vi_operators(home, part, parts=4):
	"""Una parte de VI_OPERATORS en su propio terminal: así las partes van en paralelo."""
	cases = [(index, case) for index, case in enumerate(VI_OPERATORS) if index % parts == part]
	term = start(120, 10, home)
	term.action("set -o vi\r", quiet=0.3)
	for index, (text, keys, _) in cases:
		term.action("echo " + text, quiet=0.1)
		term.action("\x1b", quiet=0.1)
		for key in keys:
			term.action(key, quiet=0.08)
		# Vuelve al modo comando y marca la línea con su número, que la hace única en el historial
		term.action("\x1b", quiet=0.1)
		term.action(f"IZ{index} \x1b", quiet=0.1)
		term.action("\r", quiet=0.2)
	term.close()

	entries = {}
	for entry in history_lines(home):
		match = re.match(r"Z(\d+) (.*)$", entry, re.S)
		if match:
			entries[int(match.group(1))] = match.group(2)
	failures = []
	for index, (text, keys, expected) in cases:
		got = entries.get(index)
		if got != expected:
			failures.append(f"echo {text!r} + {keys!r}: esperado {expected!r}, obtenido {got!r}")
	if failures:
		return False, f"{len(failures)} de {len(cases)}: " + "; ".join(failures[:6])
	return True, f"{len(cases)} casos"


def test_operadores_vi_1(home):
	"""c, d e y con movimientos y contadores en vi dejan la misma línea que bash (1 de 4)."""
	return check_vi_operators(home, 0)


def test_operadores_vi_2(home):
	"""c, d e y con movimientos y contadores en vi dejan la misma línea que bash (2 de 4)."""
	return check_vi_operators(home, 1)


def test_operadores_vi_3(home):
	"""c, d e y con movimientos y contadores en vi dejan la misma línea que bash (3 de 4)."""
	return check_vi_operators(home, 2)


def test_operadores_vi_4(home):
	"""c, d e y con movimientos y contadores en vi dejan la misma línea que bash (4 de 4)."""
	return check_vi_operators(home, 3)


# Cortes y pegado: (texto, teclas, línea tras el prompt «$ », columna del cursor tras el prompt).
# El anillo de cortes dura toda la sesión, así que cada caso cuenta con lo cortado en los de antes:
# cada lista va entera y en orden en un mismo terminal. Los resultados de las listas _BASH son los
# de bash 5.2; los de _42SH, lo que 42sh hace mejor (docs/manual/paginas/mejoras.md): Alt+W, Inicio y Fin de rxvt y
# en el modo comando de vi, y Ctrl+Espacio, que no mete un NUL en la línea
KILLS_EMACS_BASH = [
	('uno dos tres', "\x01\x0b\x19", 'uno dos tres', 12),
	('uno dos tres', "\x17\x17\x19", 'uno dos tres', 12),
	('uno dos tres', "\x17\x02\x02\x17\x19", 'uno dos', 6),
	('uno dos tres', "\x02\x02\x02\x02\x15\x19", 'uno dos tres', 8),
	('uno dos tres', "\x01\x1bd\x1bd\x19", 'uno dos tres', 7),
	('uno dos tres', "\x0bX\x15\x19\x1by", 'uno dos', 7),
	('uno dos tres', "\x1b\x7f\x19", 'uno dos tres', 12),
	('uno dos tres', "\x0b\x19\x19", 'uno dos trestrestres', 20),
	('uno dos tres', "\x1by", 'uno dos tres', 12),
	('uno dos tres', "\x17\x01\x0b\x19\x1by\x1by", 'tres', 4),
	('uno dos tres', "\x17\x19\x1f", 'uno dos', 8),
	('uno.dos  tres', "\x17\x17\x19", 'uno.dos  tres', 13),
	('uno.dos  tres', "\x1b\x7f\x1b\x7f\x19", 'uno.dos  tres', 13),
	('uno.dos tres', "\x01\x1bd\x1bd\x19", 'uno.dos tres', 7),
	('uno dos tres', "\x01\x1bf\x1bf\x0b\x01\x19", ' tresuno dos', 5),
	('uno dos tres', "\x1bb\x1bb\x17\x19", 'uno dos tres', 4),
	('uno dos tres', "\x02\x02\x1bd\x19", 'uno dos tres', 12),
	('añó ñú dos', "\x1bb\x1bb\x1bd\x19\x19", 'añó ñúñú dos', 8),
	('uno dos tres', "\x1bOHX\x1bOFY", 'Xuno dos tresY', 14),
	('uno dos tres', "\x1b[1~X\x1b[4~Y", 'Xuno dos tresY', 14),
	('uno dos tres', "\x1bOD\x1bODZ", 'uno dos trZes', 11),
	('uno dos', "\x01\x16\x09X", '      Xuno dos', 7),
	('uno dos', "\x16\x01\x16\x1b", 'uno dos^A^[', 11),
	('uno dos', "\x16\x0dX", 'uno dos^MX', 10),
	('uno dos tres', "\x01\x1bf\x00\x1bf\x18\x18Z", 'unoZ dos tres', 4),
	('uno dos tres', "\x18\x18Z", 'Zuno dos tres', 1),
	('uno dos tres', "\x02\x02\x00\x01\x18\x18Z\x18\x18W", 'Wuno dos trZes', 1),
	('uno dos tres', "\x17\x18\x15", 'uno dos tres', 12),
	('uno dos tres', "\x18aZ", 'uno dos tresZ', 13),
	('uno dos tres', "\x1bF\x1bB\x1bDQ", 'uno dos Q', 9),
]

KILLS_EMACS_42SH = [
	('uno dos tres', "\x1b[7~X\x1b[8~Y", 'Xuno dos tresY', 14),
	('uno dos tres', "\x1bw\x05\x19", 'uno dos tresuno dos tres', 24),
	('uno dos tres', "\x01\x00\x1bf\x1bw\x05\x19", 'uno dos tresuno', 15),
	('uno dos tres', "\x01\x1bf\x00\x05\x1bw\x01\x19", ' dos tresuno dos tres', 9),
	('uno dos tres', "\x00\x1bw\x19", 'uno dos tres dos tres', 21),
	('uno dos', "\x16\x00X", 'uno dosX', 8),
]

KILLS_VI_BASH = [
	('abc', "\x1b0xp", 'bac', 1),
	('abc', "\x1b0xxp", 'cb', 1),
	('abcd', "\x1bXp", 'abdc', 3),
	('uno dos', "\x1b0wDP", 'unodos', 5),
	('uno dos', "\x1b0wCzz\x1bp", 'uno zzdos', 8),
	('uno dos', "\x1b0slz\x1bp", 'lzuno dos', 2),
	('uno dos', "\x1bSzz\x1bp", 'zzuno dos', 8),
	('uno dos', "\x17\x1bP", 'unodos', 5),
	('uno dos', "\x17\x19", 'uno dos', 7),
	('uno dos', "\x15\x19", 'uno dos', 7),
	('uno dos', "\x1b0dwxP", 'dos', 0),
	('uno dos', "\x1b0dwdwP", 'dos', 2),
	('uno dos', "\x1b0ywxp", 'nuo dos', 1),
	('uno dos', "\x1b0wy$0P", 'dosuno dos', 2),
	('uno dos tres', "\x17\x17\x19", 'uno dos', 8),
	('uno dos tres', "\x17X\x17\x19", 'uno dos X', 9),
	('uno dos', "\x16\x09X", 'uno dos       X', 15),
	('uno dos', "\x1b03xp", ' unodos', 3),
]

KILLS_VI_42SH = [
	('uno dos', "\x1b\x1b[1~iX\x1b\x1bOFaY", 'Xuno dosY', 9),
	('uno dos', "\x1b0\x1b[4~iZ", 'uno doZs', 7),
	('uno dos', "\x00X", 'uno dosX', 8),
]


def split_keys(keys, emacs):
	"""Las teclas una a una: ESC[...final y ESC O x enteras y, en emacs, ESC con la tecla siguiente (Meta)."""
	out, i = [], 0
	while i < len(keys):
		if keys[i] == "\x1b" and i + 1 < len(keys) and keys[i + 1] == "[":
			j = i + 2
			while j < len(keys) and not ("@" <= keys[j] <= "~"):
				j += 1
			out.append(keys[i:j + 1])
			i = j + 1
		elif keys[i] == "\x1b" and i + 2 < len(keys) and keys[i + 1] == "O":
			out.append(keys[i:i + 3])
			i += 3
		elif keys[i] == "\x1b" and i + 1 < len(keys) and emacs:
			out.append(keys[i:i + 2])
			i += 2
		else:
			out.append(keys[i])
			i += 1
	return out


def check_kills(home, mode, cases):
	"""Escribe cada caso, pulsa sus teclas y compara la línea y el cursor; Ctrl+C pasa al siguiente."""
	term = start(120, 10, home)
	term.action(f"PS1='$ '; set -o {mode}\r", quiet=0.4)
	failures = []
	for text, keys, expected, column in cases:
		term.action(text, quiet=0.1)
		for key in split_keys(keys, mode == "emacs"):
			term.action(key, quiet=0.08)
		row, col = term.cursor()
		got = (term.lines()[row].rstrip()[2:], col - 2)
		if got != (expected, column):
			failures.append(f"{text!r} + {keys!r}: esperado {(expected, column)!r}, obtenido {got!r}")
		term.action("\x03", quiet=0.2)
	term.close()
	if failures:
		return False, f"{len(failures)} de {len(cases)}: " + "; ".join(failures[:4])
	return True, f"{len(cases)} casos"


def test_cortes_emacs(home):
	"""Ctrl+K, Ctrl+U, Ctrl+W, Alt+D, Alt+Backspace, Ctrl+Y y Alt+Y, Alt+F y Alt+B, la marca, Ctrl+V e
	Inicio y Fin en sus secuencias dejan en emacs la misma línea que bash."""
	return check_kills(home, "emacs", KILLS_EMACS_BASH)


def test_cortes_emacs_mejoras(home):
	"""Alt+W copia la zona entre la marca y el cursor, o la línea entera sin marca; Inicio y Fin de rxvt."""
	return check_kills(home, "emacs", KILLS_EMACS_42SH)


def test_cortes_vi(home):
	"""x, X, D, C, s, S, d, y, Ctrl+W y Ctrl+U guardan en el anillo, y p, P y Ctrl+Y pegan, como en bash."""
	return check_kills(home, "vi", KILLS_VI_BASH)


def test_cortes_vi_mejoras(home):
	"""Inicio y Fin en el modo comando de vi, y Ctrl+Espacio en el modo inserción no inserta nada."""
	return check_kills(home, "vi", KILLS_VI_42SH)


def test_anillo_compartido(home):
	"""Lo cortado en emacs se pega con p en vi, y lo borrado en vi con Ctrl+Y en emacs."""
	term = start(120, 10, home)
	term.action("PS1='$ '\r", quiet=0.4)
	term.action("echo uno dos\x17", quiet=0.1)
	term.action("\x03", quiet=0.2)
	term.action("set -o vi\r", quiet=0.4)
	term.action("echo ", quiet=0.1)
	term.action("\x1b", quiet=0.1)
	term.action("p", quiet=0.1)
	row, _ = term.cursor()
	vi_line = term.lines()[row].rstrip()
	term.action("0x", quiet=0.1)
	term.action("\x03", quiet=0.2)
	term.action("set -o emacs\r", quiet=0.4)
	term.action("\x19", quiet=0.1)
	row, _ = term.cursor()
	emacs_line = term.lines()[row].rstrip()
	term.close()
	if vi_line != "$ echo dos" or emacs_line != "$ e":
		return False, f"vi {vi_line!r}, emacs {emacs_line!r}"
	return True, ""


def test_portapapeles_del_sistema(home):
	"""Con set -o system_clipboard, cada corte y cada copia van también al portapapeles con OSC 52,
	y los cortes seguidos mandan la entrada entera. Sin la opción, no se manda nada."""
	term = start(120, 10, home)
	term.action("echo uno dos\x17", quiet=0.1)
	term.action("\x03", quiet=0.2)
	before = list(term.clipboard)
	term.action("set -o system_clipboard\r", quiet=0.4)
	term.action("echo uno dos\x17\x17", quiet=0.2)
	term.action("\x03", quiet=0.2)
	term.action("echo ñú\x1bw", quiet=0.2)
	term.action("\x03", quiet=0.2)
	got = list(term.clipboard)
	term.close()
	if before or got != ["dos", "uno dos", "echo ñú"]:
		return False, f"sin la opción {before!r}, con ella {got!r}"
	return True, ""


def screen_text(term):
	return [line.rstrip() for line in term.lines()]


def test_read_en_el_terminal(home):
	"""read en el terminal: -s no muestra lo escrito, -n vuelve sin Enter, -p sale por pantalla
	y una barra al final pide la línea siguiente con PS2, como bash."""
	term = start(80, 24, home)
	term.action("read -s -p 'clave: ' x; echo \"[$x]\"\r", quiet=0.4)
	term.action("secreto\r", quiet=0.4)
	term.action("read -n 3 y; echo \"[$y]\"\r", quiet=0.4)
	term.action("abc", quiet=0.5)
	term.action("read z; echo \"[$z]\"\r", quiet=0.4)
	term.action("ab\\\r", quiet=0.4)
	term.action("cd\r", quiet=0.4)
	lines = screen_text(term)
	term.close()
	if "clave: [secreto]" not in lines:
		return False, f"read -s: {lines!r}"
	if "abc[abc]" not in lines:
		return False, f"read -n: {lines!r}"
	if "> cd" not in lines or "[abcd]" not in lines:
		return False, f"continuación: {lines!r}"
	return True, ""


def test_read_e_con_el_editor(home):
	"""read -e edita la línea con el editor y el texto de -i; Ctrl+D en la línea vacía es el
	final de la entrada y Ctrl+C corta la orden con 130."""
	term = start(80, 24, home)
	term.action("read -e -p 'ed: ' -i medio x; echo \"[$x]\"\r", quiet=0.5)
	term.action("\x01A\x05Z\r", quiet=0.5)
	term.action("read -e x; echo \"$? [$x]\"\r", quiet=0.5)
	term.action("\x04", quiet=0.5)
	term.action("read -e x; echo no\r", quiet=0.5)
	term.action("ab\x03", quiet=0.5)
	term.action("echo \"rc=$?\"\r", quiet=0.4)
	lines = screen_text(term)
	term.close()
	if "ed: AmedioZ" not in lines or "[AmedioZ]" not in lines:
		return False, f"read -e -i: {lines!r}"
	if "1 []" not in lines:
		return False, f"Ctrl+D: {lines!r}"
	if "no" in lines or "rc=130" not in lines:
		return False, f"Ctrl+C: {lines!r}"
	if history_lines(home)[-2:] != ["echo \"rc=$?\"", "exit"]:
		return False, f"historial {history_lines(home)!r}"
	return True, ""


def test_read_ctrl_c(home):
	"""Ctrl+C mientras read espera corta la línea entera con 130, como bash."""
	term = start(80, 24, home)
	term.action("read x; echo no\r", quiet=0.4)
	term.action("ab\x03", quiet=0.5)
	term.action("echo \"rc=$?\"\r", quiet=0.4)
	lines = screen_text(term)
	term.close()
	if "no" in lines or "rc=130" not in lines:
		return False, f"pantalla: {lines!r}"
	return True, ""

#pragma endregion

#pragma region "Main"


def test_tmout(home):
	"""Con TMOUT, el shell sale si la orden no llega a tiempo, también a medio escribir o en una
	línea de continuación: avisa por la salida estándar y sale con el último código, como bash."""
	term = start(80, 24, home)
	term.action("TMOUT=1; false\r", quiet=0.3)
	term.action("ech", quiet=1.8)
	text = term.text()
	status = term.poll()
	term.close()
	if "timed out waiting for input: auto-logout" not in text:
		return False, f"sin aviso: {text!r}"
	if status != 1:
		return False, f"código de salida {status!r}"

	term = start(80, 24, home)
	term.action("TMOUT=1\r", quiet=0.3)
	term.action("echo \"a\r", quiet=1.8)
	text = term.text()
	status = term.poll()
	term.close()
	if "timed out waiting for input" not in text or "syntax error" in text:
		return False, f"en PS2: {text!r}"
	if status != 0:
		return False, f"código de salida en PS2 {status!r}"
	return True, ""


def test_prompts(home):
	"""PS1 y PS2 con sus secuencias, PROMPT_COMMAND (también como array) sin cambiar $?, y PS0
	antes de cada orden, como bash."""
	term = start(80, 24, home)
	term.action("PS1='\\u\\$ '; PS2='cont> '\r", quiet=0.4)
	term.action("PROMPT_COMMAND='echo pc; false'\r", quiet=0.4)
	term.action("true\r", quiet=0.4)
	term.action("echo rc=$?\r", quiet=0.4)
	term.action("PS0='[ps0]'; PROMPT_COMMAND=('echo a' 'echo b')\r", quiet=0.4)
	term.action("echo \"x\r", quiet=0.4)
	term.action("y\"\r", quiet=0.4)
	term.action("PS1='L1\\nL2 '; PROMPT_COMMAND=; PS0=\r", quiet=0.4)
	term.action("echo fin\r", quiet=0.4)
	lines = screen_text(term)
	term.close()
	user = pwd.getpwuid(os.getuid()).pw_name
	expected = [f"{user}$ true", "pc", "rc=0", "cont> y\"", "[ps0]x", "a", "b", "L2 echo fin", "fin"]
	missing = [line for line in expected if line not in lines]
	if missing:
		return False, f"faltan {missing!r} en {lines!r}"
	return True, ""


def test_fichero_de_inicio(home):
	"""En modo interactivo se lee ~/.42shrc (alias, funciones y PS1), como ~/.bashrc en bash."""
	with open(os.path.join(home, ".42shrc"), "w") as rc:
		rc.write("alias hola='echo desde rc'\nPS1='rc> '\nf() { echo func; }\n")
	term = start(80, 24, home)
	term.action("hola\r", quiet=0.4)
	term.action("f\r", quiet=0.4)
	lines = screen_text(term)
	term.close()
	os.remove(os.path.join(home, ".42shrc"))
	for expected in ("rc> hola", "desde rc", "rc> f", "func"):
		if expected not in lines:
			return False, f"falta {expected!r} en {lines!r}"
	return True, ""


def test_historial_sesiones(home):
	"""Dos sesiones a la vez no se pisan el historial: al salir, cada una mezcla lo suyo con lo que
	la otra ya guardó, y history -n trae lo que la otra ha guardado con history -a."""
	first = start(80, 24, home)
	second = start(80, 24, home)
	first.action("echo a1\r", quiet=0.3)
	second.action("echo b1\r", quiet=0.3)
	first.action("echo a2\r", quiet=0.3)
	first.action("history -a\r", quiet=0.4)
	second.action("history -n\r", quiet=0.4)
	second.action("history\r", quiet=0.4)
	lines = screen_text(second)
	first.close()
	second.close()
	if not any(line.endswith("echo a2") for line in lines):
		return False, f"history -n: {lines!r}"
	history = history_lines(home)
	for entry in ("echo a1", "echo b1", "echo a2", "history -a", "history -n", "history"):
		if history.count(entry) != 1:
			return False, f"{entry!r} en el historial {history!r}"
	if history.count("exit") != 2:
		return False, f"historial {history!r}"
	return True, ""


def test_historial_borrado(home):
	"""Sin histappend, tras history -c el fichero queda al salir como la lista, como en bash."""
	first = start(80, 24, home)
	first.action("echo uno\r", quiet=0.3)
	first.close()
	second = start(80, 24, home)
	second.action("history -c\r", quiet=0.3)
	second.action("echo dos\r", quiet=0.3)
	second.close()
	history = history_lines(home)
	if history == ["echo dos", "exit"]:
		return True, ""
	return False, f"historial {history!r}"


def test_salida_de_fondo_al_editar(home):
	"""Lo que escribe un trabajo en segundo plano mientras se edita sale como en bash: la primera
	línea detrás del prompt y las siguientes en la columna 0, no en escalera (OPOST y ONLCR siguen
	activos en el modo crudo, como en readline)."""
	term = start(80, 24, home)
	term.action("\x0c", quiet=0.3)
	term.action("(sleep 0.5; echo uno; echo dos; echo tres) &\r", quiet=0.3)
	term.pump(quiet=1.5)
	lines = screen_text(term)
	term.close("exit\r")
	if not any(line.endswith("> uno") for line in lines) or "dos" not in lines or "tres" not in lines:
		return False, f"pantalla: {[line for line in lines if line]}"
	return True, ""


def test_lines_columns(home):
	"""LINES y COLUMNS como en bash: el editor las pone con el tamaño del terminal al empezar y al
	redimensionar, también sin checkwinsize, como readline."""
	term = start(80, 24, home)
	term.action("\x0c", quiet=0.3)
	term.action("echo A[$COLUMNS $LINES]\r", quiet=0.4)
	lines = screen_text(term)
	term.resize(50, 20)
	term.action("echo B[$COLUMNS $LINES]\r", quiet=0.4)
	term.action("shopt -u checkwinsize\r", quiet=0.3)
	term.resize(60, 22)
	term.action("echo C[$COLUMNS $LINES]\r", quiet=0.4)
	lines += screen_text(term)
	term.close("exit\r")
	for expected in ("A[80 24]", "B[50 20]", "C[60 22]"):
		if expected not in lines:
			return False, f"falta {expected}: {[line for line in lines if line]}"
	return True, ""


def test_cmdhist(home):
	"""Sin cmdhist, como bash: cada línea de una orden de varias líneas es una entrada, tal como
	se escribió, sin las líneas de solo comentario y sin HISTCONTROL en las siguientes."""
	term = start(80, 30, home)
	for line in ("HISTCONTROL=ignorespace", "shopt -u cmdhist", "if true", "", "  # nota", "then echo \"a", "# dentro\"", "fi",
			"echo uno \\", "dos", " for i in 1", "do :; done", "shopt -s cmdhist", "if true", "then :; fi"):
		term.action(line + "\r", quiet=0.3)
	term.action("history -w\r", quiet=0.4)
	term.close("exit\r")
	history = history_lines(home)
	# La línea vacía es una entrada, pero el fichero no guarda las entradas en blanco
	expected = ["shopt -u cmdhist", "if true", "then echo \"a", "# dentro\"", "fi", "echo uno \\", "dos",
			"shopt -s cmdhist", "if true; then :; fi", "history -w"]
	if "history -w" not in history or history[history.index("history -w") + 1 - len(expected):history.index("history -w") + 1] != expected:
		return False, f"historial: {history!r}"
	return True, ""


def test_fc(home):
	"""fc como bash: lista con el número y un tabulador, -s cambia texto y ocupa en el historial
	el lugar de fc, y la edición abre el editor y ejecuta lo editado mostrándolo (set -v)."""
	# Con exec, el sh del editor no sigue vivo con su script abierto: bajo valgrind
	# contaría como descriptor abierto de un programa lanzado por 42sh
	editor = os.path.join(home, "editor.sh")
	with open(editor, "w") as script:
		script.write("#!/bin/sh\nexec sed -i 's/uno/UNO/' \"$1\"\n")
	os.chmod(editor, 0o755)
	term = start(80, 30, home)
	term.action("echo uno\r", quiet=0.3)
	term.action("echo dos\r", quiet=0.3)
	term.action("fc -l\r", quiet=0.4)
	term.action("fc -s dos=tres echo\\ d\r", quiet=0.4)
	term.action(f"fc -e {editor} echo\\ uno\r", quiet=0.6)
	term.action("fc -ln -1\r", quiet=0.4)
	lines = screen_text(term)
	term.action("exit\r", quiet=0.4)
	term.close()
	if not any(re.fullmatch(r"1 +echo uno", line) for line in lines) or not any(re.fullmatch(r"2 +echo dos", line) for line in lines):
		return False, f"listado: {lines!r}"
	if "echo tres" not in lines or "tres" not in lines:
		return False, f"fc -s: {lines!r}"
	if lines.count("echo UNO") < 1 or "UNO" not in lines:
		return False, f"edición: {lines!r}"
	history = history_lines(home)
	if history[:4] != ["echo uno", "echo dos", "fc -l", "echo tres"] or "echo UNO" not in history or any(line.startswith("fc -s") or line.startswith("fc -e") for line in history):
		return False, f"historial {history!r}"
	return True, ""


def run_one(name):
	"""Ejecuta un test en su propio HOME. Devuelve (nombre, correcto, detalle)."""
	func = globals()["test_" + name]
	home = tempfile.mkdtemp(prefix="42sh-editor-")
	try:
		ok, detail = func(home)
	except Exception as error:  # Un test que revienta cuenta como fallo, no detiene el resto.
		ok, detail = False, f"excepción: {error!r}"
	finally:
		shutil.rmtree(home, ignore_errors=True)
	return name, ok, detail


def main():
	args = [arg for arg in sys.argv[1:] if arg != "-v"]
	verbose = "-v" in sys.argv[1:]
	if not os.access(SH42, os.X_OK):
		print(f"run.py: no se encuentra {SH42}; compila con make o define SH42", file=sys.stderr)
		return 2

	names = [name[5:] for name, func in globals().items() if name.startswith("test_") and callable(func)]
	if args:
		names = [name for name in names if name in args]

	# Cada test va en su proceso, con su terminal y su HOME: hasta JOBS a la vez (por defecto,
	# los núcleos). Los resultados salen en el orden de los tests
	workers = int(os.environ.get("JOBS", os.cpu_count() or 4))
	with concurrent.futures.ProcessPoolExecutor(max_workers=max(1, workers)) as pool:
		results = list(pool.map(run_one, names))

	passed = 0
	for name, ok, detail in results:
		if ok:
			passed += 1
			if verbose:
				print(f"ok    {name}" + (f" ({detail})" if detail else ""))
		else:
			print(f"FALLO {name}: {globals()['test_' + name].__doc__}\n      {detail}")

	print(f"\n{passed}/{len(names)} tests correctos")
	return 0 if passed == len(names) else 1


if __name__ == "__main__":
	sys.exit(main())

#pragma endregion
