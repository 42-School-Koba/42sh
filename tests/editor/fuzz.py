"""Fuzzing del editor de línea: teclas al azar en un terminal emulado.

Uso:	tests/editor/venv/bin/python tests/editor/fuzz.py [segundos]
		Sin segundos, corre 10 minutos.

Variables:
		SH42	binario a probar (por defecto, ./42sh-asan en la raíz; se compila con make asan)
		SEED	semilla de la primera ronda (por defecto, al azar). Cada ronda usa la siguiente

Cada ronda abre el shell en un terminal de tamaño al azar, en modo emacs o vi, y envía tandas
de teclas al azar: texto ancho, combinante e inválido, movimientos, borrados, yank, deshacer,
búsqueda con Ctrl+R, historial, autocompletado, pegados y cambios de tamaño. Tras cada tanda
comprueba que el shell sigue vivo y responde: Ctrl+C y un echo con una marca que tiene que
salir en la pantalla. Al final sale con exit y busca informes de ASan, fugas incluidas.
Cada ronda repite además la comprobación de pantalla y buffer de run.py con su semilla.

Un fallo se guarda en tests/editor/fallos/ con la semilla, el terminal y las teclas, y se
reproduce con SEED=<semilla> y un tiempo corto.
"""

import glob
import os
import random
import shutil
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from term import Term  # noqa: E402
import run  # noqa: E402

ROOT = run.ROOT
SH42 = os.path.abspath(os.environ.get("SH42", os.path.join(ROOT, "42sh-asan")))
FAILS = os.path.join(ROOT, "tests", "editor", "fallos")

#pragma region "Teclas"

# Fuera quedan las teclas que aceptan la línea, salen del shell, lo suspenden o abren un editor
TEXT = ["a", "z", "0", " ", "-", "'", "\"", "$", "(", ")", "{", "|", ";", "\\", "漢", "é", "é", "ñ", "😀",
		"​", "\t", "ls ", "echo ", "$HOME", "${", "$(", "~/", "/us"]
INVALID = [b"\xff", b"\xc3", b"\xe6\xbc", b"\x1b[", b"\x1b[1;", b"\x1bO", b"\x1b[999;999R", b"\x00"]
# Ctrl+V va siempre con su tecla: suelto al final de una tanda, insertaría el Ctrl+C que la cierra
EMACS = ["\x1b[D", "\x1b[C", "\x1b[A", "\x1b[B", "\x1b[H", "\x1b[F", "\x1b[1;5D", "\x1b[1;5C", "\x1b[3~",
		"\x01", "\x05", "\x02", "\x06", "\x7f", "\x08", "\x0b", "\x15", "\x17", "\x19", "\x14", "\x1f",
		"\x12", "\x07", "\x0c", "\x10", "\x0e", "\x16x", "\x1bb", "\x1bf", "\x1bd", "\x1b\x7f", "\x1b.",
		"\x1bu", "\x1bl", "\x1bc", "\x1by", "\x1b", "\x00", "\x1bw", "\x18\x18", "\x18\x15", "\x18",
		"\x16\t", "\x16\x1b[A", "\x1bOH", "\x1bOF", "\x1b[1~", "\x1b[4~", "\x1b[7~", "\x1b[8~", "\x1bOD"]
VI = ["h", "l", "w", "b", "e", "W", "B", "E", "0", "$", "^", "x", "X", "D", "C", "S", "s", "rq", "dw", "db",
		"dd", "cw", "yw", "yy", "p", "P", "u", ".", "~", "fa", "Fz", "ta", ";", ",", "i", "a", "A", "I", "k",
		"j", "G", "3", "R", "\x1b", "\x7f", "\x0c", "\t", "\x15", "\x17"]


def random_key(rng, vi, insert):
	"""Una tecla; en vi, las de modo comando solo tras un Esc."""
	choice = rng.random()
	if choice < 0.05:
		return rng.choice(INVALID)
	if vi and not insert:
		return rng.choice(VI)
	if choice < 0.55:
		return rng.choice(TEXT)
	if vi:
		return rng.choice(["\x1b", "\x7f", "\x17", "\x15", "\x19", "\x16\t", "\t", "\x1b[D", "\x1b[C", "\x1b[A",
							"\x1b[B", "\x1bOH", "\x1b[4~"])
	return rng.choice(EMACS)


def random_batch(rng, vi):
	"""Una tanda de teclas. En vi se sigue si se está en modo inserción o comando, a grandes rasgos."""
	keys, insert = [], True
	for _ in range(rng.randint(1, 60)):
		key = random_key(rng, vi, insert)
		keys.append(key)
		if vi and key == "\x1b":
			insert = False
		elif vi and not insert and key in ("i", "a", "A", "I", "C", "S", "s", "cw", "R"):
			insert = True
	return keys

#pragma endregion

#pragma region "Ronda"


def wait_for(term, text, timeout):
	"""Lee la salida hasta que alguna fila de la pantalla es exactamente <text>."""
	deadline = time.monotonic() + timeout
	while time.monotonic() < deadline:
		term.pump(quiet=0.05, limit=0.3)
		if any(line.strip() == text for line in term.lines()):
			return True
		if term.poll() is not None:
			return False
	return False


def asan_reports(home):
	reports = []
	for path in glob.glob(os.path.join(home, "asan.*")):
		with open(path, encoding="utf-8", errors="replace") as report:
			reports.append(report.read())
	return reports


def fuzz_round(seed):
	"""Una ronda. Devuelve None si todo va bien, o el texto del fallo."""
	rng = random.Random(seed)
	vi = rng.random() < 0.4
	cols, rows = rng.randint(8, 100), rng.randint(3, 30)
	home = tempfile.mkdtemp(prefix="42sh-fuzz-")
	os.environ["ASAN_OPTIONS"] = f"log_path={home}/asan:detect_leaks=1"
	sent = []
	failure = None
	screen = ""

	term = Term([SH42], cols, rows, home)
	try:
		term.pump(quiet=0.5)
		setup = "set -o vi\r" if vi else ""
		term.action(setup + "echo uno\recho dos dos\recho tres\r", quiet=0.3)

		for batch in range(rng.randint(3, 12)):
			keys = random_batch(rng, vi)
			sent.append(keys)
			for key in keys:
				term.send(key)
				term.pump(quiet=0.005, limit=0.2)
			if rng.random() < 0.15:
				term.paste("".join(rng.choice(TEXT) for _ in range(rng.randint(1, 30))), quiet=0.05)
			if rng.random() < 0.15:
				cols, rows = rng.randint(8, 100), rng.randint(3, 30)
				term.resize(cols, rows, quiet=0.05)

			if term.poll() is not None:
				failure = f"el shell ha terminado con {term.status} en la tanda {batch}"
				break
			mark = f"FIN{batch}x{seed % 1000}"
			term.send("\x03")
			term.pump(quiet=0.05)
			term.send(f"echo {mark}\r")
			if not wait_for(term, mark, 10.0):
				failure = f"el shell no responde tras la tanda {batch}"
				break
	finally:
		if failure:
			screen = "\n".join(line.rstrip() for line in term.lines()) + f"\ncursor: {term.cursor()}\n"
		term.close()

	reports = asan_reports(home)
	if reports:
		failure = (failure + "\n" if failure else "") + "informe de ASan:\n" + reports[0]
	if not failure and term.status not in (0, None):
		failure = f"exit ha terminado con {term.status}"
	shutil.rmtree(home, ignore_errors=True)

	if not failure:
		home = tempfile.mkdtemp(prefix="42sh-fuzz-")
		try:
			# Con menos columnas, el prompt ocupa más de una fila y la comprobación no lo sigue
			ok, detail = run.screen_matches_buffer(home, vi, seed=seed, trials=4, cols=rng.randint(24, 60))
			if not ok:
				failure = f"pantalla y buffer: {detail}"
		finally:
			shutil.rmtree(home, ignore_errors=True)

	if failure:
		return f"semilla {seed}, {'vi' if vi else 'emacs'}, terminal {cols}x{rows}\n{failure}\nteclas: {sent!r}\npantalla:\n{screen}"
	return None

#pragma endregion

#pragma region "Main"


def main():
	seconds = float(sys.argv[1]) if len(sys.argv) > 1 else 600.0
	if not os.access(SH42, os.X_OK):
		print(f"fuzz.py: no se encuentra {SH42}; compila con make asan o define SH42", file=sys.stderr)
		return 2

	seed = int(os.environ.get("SEED", random.randrange(1 << 30)))
	deadline = time.monotonic() + seconds
	rounds, failures = 0, 0
	while time.monotonic() < deadline:
		failure = fuzz_round(seed)
		rounds += 1
		if failure:
			failures += 1
			os.makedirs(FAILS, exist_ok=True)
			with open(os.path.join(FAILS, f"semilla-{seed}.txt"), "w", encoding="utf-8") as saved:
				saved.write(failure)
			print(f"FALLO {failure.splitlines()[0]}: {failure.splitlines()[1][:200]}", flush=True)
		seed += 1

	print(f"{rounds} rondas, {failures} fallos")
	return 1 if failures else 0


if __name__ == "__main__":
	sys.exit(main())

#pragma endregion
