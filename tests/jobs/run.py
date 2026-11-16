"""Tests de control de trabajos y señales en un terminal emulado.

Uso:	tests/editor/venv/bin/python tests/jobs/run.py [-v] [nombre...]
		Sin nombres, ejecuta todos los tests.

Variables:
		SH42		binario a probar (por defecto, ./42sh en la raíz del repositorio)
		SH42_SLOW	multiplica las esperas, para un binario lento como bajo valgrind (por defecto, 1)
		JOBS		tests a la vez, cada uno en su terminal y su HOME (por defecto, los núcleos)

Usa el emulador de terminal de los tests del editor (tests/editor/term.py), con su entorno
virtual. No compara con bash, porque la pantalla tiene PID y tiempos: cada test busca los
mensajes de bash, como "[1]+  Stopped", y comprueba que el shell sigue respondiendo.

Los procesos de los tests llevan duraciones únicas (sleep 4242...) para poder comprobar al
final que no queda ninguno vivo.
"""

import concurrent.futures
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tests", "editor"))
from term import Term  # noqa: E402

SH42 = os.path.abspath(os.environ.get("SH42", os.path.join(ROOT, "42sh")))

# Las esperas de cada tecla se multiplican por este factor
SLOW = float(os.environ.get("SH42_SLOW", "1"))

# Duraciones de sleep reservadas para estos tests
MARKS = ("4242", "4243", "4244", "4245", "4246", "4247", "4248", "4249", "4250")

#pragma region "Utilidades"


class SlowTerm(Term):
	"""El terminal emulado con las esperas multiplicadas por SLOW."""

	def action(self, data, quiet=0.25):
		return super().action(data, quiet=quiet * SLOW)

	def kill(self, sig, quiet=0.4):
		return super().kill(sig, quiet=quiet * SLOW)


def start(home, cols=100, rows=30):
	term = SlowTerm([SH42], cols, rows, home)
	term.pump(quiet=0.6 * SLOW)
	return term


def screen(term):
	return [line.rstrip() for line in term.lines()]


def has_line(term, pattern):
	"""Alguna línea de la pantalla cumple la expresión regular."""
	return any(re.search(pattern, line) for line in screen(term))


def alive_and_responds(term):
	"""El shell sigue vivo y ejecuta una orden nueva."""
	term.action("\x15echo responde\r", quiet=0.5)
	return term.poll() is None and "responde" in screen(term)


def processes_of(home):
	"""PIDs de los procesos con el HOME de un test: los tests corren a la vez y cada uno solo
	mira los suyos."""
	mine = []
	for entry in os.listdir("/proc"):
		if not entry.isdigit():
			continue
		try:
			with open(f"/proc/{entry}/environ", "rb") as environ:
				if f"HOME={home}".encode() in environ.read().split(b"\0"):
					mine.append(int(entry))
		except OSError:
			pass
	return mine


def leftover_processes(home):
	"""Procesos de este test que siguen vivos."""
	mine = set(processes_of(home))
	result = subprocess.run(["ps", "-eo", "pid,args"], capture_output=True, text=True)
	return [line.strip() for line in result.stdout.splitlines()
		if any(f"sleep {mark}" in line for mark in MARKS) and int(line.split()[0]) in mine]


def kill_leftovers(home):
	for line in leftover_processes(home):
		try:
			os.kill(int(line.split()[0]), signal.SIGKILL)
		except (ProcessLookupError, ValueError):
			pass


def finish(term, ok, detail):
	"""Cierra el shell y devuelve el resultado del test."""
	term.close(keys="\x15exit\rexit\r", wait=3.0 * SLOW)
	return ok, detail


#pragma endregion

#pragma region "Señales"


def test_ctrl_c_prompt_vacio(home):
	"""Ctrl+C en un prompt vacío deja otro prompt vacío."""
	term = start(home)
	term.action("\x03", quiet=0.4)
	ok = alive_and_responds(term)
	return finish(term, ok, "" if ok else f"pantalla: {screen(term)}")


def test_ctrl_c_en_un_comando(home):
	"""Ctrl+C termina el comando en primer plano y el shell sigue."""
	term = start(home)
	term.action("sleep 4242\r", quiet=0.6)
	term.action("\x03", quiet=0.6)
	ok = alive_and_responds(term)
	return finish(term, ok, "" if ok else f"pantalla: {screen(term)}")


def test_ctrl_barra_en_un_comando(home):
	"""Ctrl+\\ termina cat con el mensaje de SIGQUIT y el shell sigue."""
	term = start(home)
	term.action("cat\r", quiet=0.6)
	term.action("\x1c", quiet=0.6)
	quit_message = has_line(term, r"Quit")
	ok = quit_message and alive_and_responds(term)
	return finish(term, ok, "" if ok else f"pantalla: {screen(term)}")


SIGNALS = [
	("SEGV", r"Segmentation fault"),
	("BUS", r"Bus error"),
	("ABRT", r"Aborted"),
	("FPE", r"Floating point exception"),
	("ILL", r"Illegal instruction"),
	("KILL", r"Killed"),
	("TERM", r"Terminated"),
	("USR1", r"User defined signal 1"),
	("HUP", r"Hangup"),
	("ALRM", r"Alarm clock"),
]


def test_senales_de_los_hijos(home):
	"""Un hijo que muere por una señal da el mensaje de bash y el shell sigue, también con SIGKILL."""
	term = start(home, rows=60)
	missing = []
	for name, message in SIGNALS:
		# $$ va entre comillas simples: lo expande sh, no 42sh
		term.action(f"sh -c 'kill -{name} $$'\r", quiet=0.6)
		if not has_line(term, message):
			missing.append(name)
		term.action("\x0c", quiet=0.3)
	ok = not missing and alive_and_responds(term)
	return finish(term, ok, "" if ok else f"sin mensaje: {missing}")


def test_ctrl_c_corta_la_linea(home):
	"""Ctrl+C mata el comando en primer plano y el resto de la línea no se ejecuta, con $? a 130."""
	term = start(home)
	term.action("sleep 4246; echo despues\r", quiet=0.6)
	term.action("\x03", quiet=0.6)
	term.action("echo codigo $?\r", quiet=0.5)
	ok = not has_line(term, r"^despues$") and has_line(term, r"^codigo 130$") and alive_and_responds(term)
	return finish(term, ok, "" if ok else f"pantalla: {screen(term)}")


def test_ctrl_c_corta_wait(home):
	"""Ctrl+C corta un wait en marcha con 130, y el trabajo sigue en segundo plano."""
	term = start(home)
	term.action("sleep 4247 &\r", quiet=0.5)
	term.action("wait\r", quiet=0.6)
	term.action("\x03", quiet=0.6)
	term.action("echo codigo $?\r", quiet=0.5)
	term.action("jobs\r", quiet=0.5)
	running = has_line(term, r"^\[1\]\+  Running +sleep 4247 &$")
	term.action("kill %1\r", quiet=0.6)
	ok = has_line(term, r"^codigo 130$") and running and alive_and_responds(term)
	return finish(term, ok, "" if ok else f"pantalla: {screen(term)}")


def test_sighup_al_shell(home):
	"""SIGHUP al shell: manda SIGHUP a sus trabajos, también a los detenidos, y muere con la señal."""
	term = start(home)
	term.action("sleep 4248 &\r", quiet=0.5)
	term.action("sleep 4249\r", quiet=0.6)
	term.action("\x1a", quiet=0.6)
	term.kill(signal.SIGHUP, quiet=0.8)
	# Con la máquina cargada, el shell puede tardar en guardar el historial, mandar SIGHUP a los
	# trabajos y morir, y los trabajos en morir: se espera hasta un plazo en vez de mirar una vez
	deadline = time.monotonic() + 5.0 * SLOW
	while time.monotonic() < deadline and (term.poll() is None or leftover_processes(home)):
		term.pump(quiet=0.05, limit=0.1)
		if term.exited: time.sleep(0.05)
	status = term.poll()
	ok = status == -signal.SIGHUP and not leftover_processes(home)
	return finish(term, ok, "" if ok else f"estado={status} quedan={leftover_processes(home)}")


#pragma endregion

#pragma region "Trabajos"


def test_segundo_plano_y_jobs(home):
	"""Un trabajo con & muestra [1] y su PID, y jobs lo lista como Running."""
	term = start(home)
	term.action("sleep 4242 &\r", quiet=0.6)
	started = has_line(term, r"^\[1\] \d+$")
	term.action("jobs\r", quiet=0.6)
	listed = has_line(term, r"^\[1\]\+  Running +sleep 4242 &$")
	term.action("kill %1\r", quiet=0.6)
	ok = started and listed and alive_and_responds(term)
	return finish(term, ok, "" if ok else f"pantalla: {screen(term)}")


def test_ctrl_z_bg_y_fg(home):
	"""Ctrl+Z detiene el trabajo, bg lo sigue en segundo plano y fg lo trae al primer plano."""
	term = start(home)
	term.action("sleep 4243\r", quiet=0.6)
	term.action("\x1a", quiet=0.6)
	stopped = has_line(term, r"^\[1\]\+  Stopped +sleep 4243$")
	term.action("jobs\r", quiet=0.5)
	term.action("bg\r", quiet=0.5)
	resumed = has_line(term, r"^\[1\]\+ sleep 4243 &$")
	term.action("fg\r", quiet=0.6)
	foreground = has_line(term, r"^sleep 4243$")
	term.action("\x03", quiet=0.6)
	ok = stopped and resumed and foreground and alive_and_responds(term)
	detail = f"detenido={stopped} bg={resumed} fg={foreground}; pantalla: {screen(term)}"
	return finish(term, ok, "" if ok else detail)


def test_varios_detenidos_y_fg(home):
	"""Tres cat en segundo plano se detienen al leer del terminal y fg los recupera uno a uno."""
	term = start(home)
	for _ in range(3):
		term.action("cat &\r", quiet=0.5)
	term.action("jobs\r", quiet=0.6)
	# Los avisos de antes del prompt y la salida de jobs repiten trabajos: cuentan los números
	stopped = len({match.group(1) for line in screen(term) if (match := re.search(r"^\[(\d)\][+ -]  Stopped +cat( &)?$", line))})
	recovered = 0
	for number in (2, 1, 3):
		term.action(f"fg %{number}\r", quiet=0.6)
		term.action("hola\r", quiet=0.4)
		if screen(term).count("hola") >= recovered + 1:
			recovered += 1
		term.action("\x04", quiet=0.6)
	term.action("jobs\r", quiet=0.5)
	ok = stopped == 3 and recovered == 3 and alive_and_responds(term)
	return finish(term, ok, "" if ok else f"detenidos={stopped} recuperados={recovered}; pantalla: {screen(term)}")


def test_fg_devuelve_los_modos_del_shell(home):
	"""Como emacs -nw &: un trabajo lee los modos del terminal mientras el shell está en el prompt,
	se detiene y, tras fg, los restaura al salir. fg vuelve a poner los del shell, y Ctrl+C sigue
	cortando el comando siguiente."""
	term = start(home)
	term.action("sh -c 'sleep 0.3; s=$(stty -g); kill -STOP $$; stty \"$s\"' &\r", quiet=1.2)
	term.action("fg\r", quiet=0.8)
	term.action("stty -a | grep -o -- '-\\?isig'\r", quiet=0.6)
	isig = "isig" in screen(term)
	term.action("sleep 4250\r", quiet=0.6)
	term.action("\x03", quiet=0.6)
	ok = isig and alive_and_responds(term)
	return finish(term, ok, "" if ok else f"isig={isig}; pantalla: {screen(term)}")


def test_avisos_en_los_puntos_de_bash(home):
	"""Como bash, el fin de un trabajo en segundo plano se avisa al acabar el trabajo en primer
	plano siguiente, no solo antes del prompt, y wait lo avisa con sus redirecciones."""
	term = start(home)
	term.action("true &\r", quiet=0.5)
	term.action("sleep 0.5; echo despues\r", quiet=1.0)
	rows = screen(term)
	done = [i for i, row in enumerate(rows) if re.search(r"Done +true", row)]
	after = [i for i, row in enumerate(rows) if row == "despues"]
	before = bool(done and after and done[0] < after[0])
	term.action("sleep 4250 &\r", quiet=0.5)
	term.action("kill -9 %1; wait %1 2>/dev/null; echo callado\r", quiet=1.0)
	silent = "callado" in screen(term) and not has_line(term, r"Killed +sleep 4250")
	ok = before and silent and alive_and_responds(term)
	return finish(term, ok, "" if ok else f"antes={before} callado={silent}; pantalla: {screen(term)}")


def test_kill_de_un_detenido(home):
	"""kill %1 termina un trabajo detenido y se avisa con Terminated."""
	term = start(home)
	term.action("sleep 4244\r", quiet=0.6)
	term.action("\x1a", quiet=0.6)
	term.action("kill %1\r", quiet=0.6)
	term.action("jobs\r", quiet=0.6)
	ok = has_line(term, r"Terminated +sleep 4244") and alive_and_responds(term)
	return finish(term, ok, "" if ok else f"pantalla: {screen(term)}")


def test_sin_avisos_con_set_m_desactivado(home):
	"""Como bash, en modo interactivo con set +m no se avisa de los trabajos que mata una señal,
	tampoco en un subshell ni en una sustitución, y con set -m sí."""
	term = start(home)
	term.action("set +m\r", quiet=0.4)
	term.action("sleep 4245 & kill -9 $!\r", quiet=0.5)
	term.action("sleep 0.3; echo uno\r", quiet=0.8)
	term.action("(sleep 4246 & kill -9 $!; sleep 0.3; echo dos)\r", quiet=0.8)
	term.action("echo $(sleep 4247 & kill -9 $!; sleep 0.3; echo tres)\r", quiet=0.8)
	silent = has_line(term, r"^tres$") and not has_line(term, r"Killed")
	term.action("set -m\r", quiet=0.4)
	term.action("sleep 4248 & kill -9 $!\r", quiet=0.5)
	term.action("sleep 0.3\r", quiet=0.8)
	reported = has_line(term, r"^\[1\]\+  Killed +sleep 4248$")
	ok = silent and reported and alive_and_responds(term)
	return finish(term, ok, "" if ok else f"callado={silent} avisado={reported}; pantalla: {screen(term)}")


def test_aviso_inmediato_con_set_b(home):
	"""Con set -b, el fin de un trabajo en segundo plano se avisa sin esperar al siguiente prompt."""
	term = start(home)
	term.action("set -b\r", quiet=0.4)
	term.action("sleep 0.3 &\r", quiet=1.2)
	ok = has_line(term, r"^\[1\]\+  Done +sleep 0\.3$") and alive_and_responds(term)
	return finish(term, ok, "" if ok else f"pantalla: {screen(term)}")


def test_jobs_entre_dos_exit(home):
	"""jobs entre dos exit no cuenta como orden intermedia: el segundo exit sale."""
	term = start(home)
	term.action("sleep 4242\r", quiet=0.6)
	term.action("\x1a", quiet=0.6)
	term.action("exit\r", quiet=0.6)
	warned = has_line(term, r"There are stopped jobs\.") and term.poll() is None
	term.action("jobs\r", quiet=0.5)
	term.action("exit\r", quiet=1.0)
	exited = term.poll() is not None
	ok = warned and exited
	return finish(term, ok, "" if ok else f"aviso={warned} salió={exited}; pantalla: {screen(term)}")


def test_salir_con_trabajos_detenidos(home):
	"""Con trabajos detenidos, el primer exit avisa y el segundo sale."""
	term = start(home)
	term.action("sleep 4245\r", quiet=0.6)
	term.action("\x1a", quiet=0.6)
	term.action("exit\r", quiet=0.6)
	warned = has_line(term, r"There are stopped jobs\.") and term.poll() is None
	term.action("exit\r", quiet=1.0)
	exited = term.poll() is not None
	ok = warned and exited
	return finish(term, ok, "" if ok else f"aviso={warned} salió={exited}; pantalla: {screen(term)}")


def test_porcentaje_y_auto_resume(home):
	"""%n como orden es fg, y con & es bg; con auto_resume, el nombre de un trabajo detenido lo
	reanuda (exact, substring o el principio)."""
	term = start(home)
	term.action("sleep 4246 &\r", quiet=0.5)
	term.action("kill -STOP %1\r", quiet=0.6)
	term.action("%1 &\r", quiet=0.5)
	background = has_line(term, r"^\[1\]\+ sleep 4246 &$")
	term.action("%1\r", quiet=0.6)
	term.action("\x1a", quiet=0.6)
	term.action("auto_resume=exact; sleep\r", quiet=0.6)
	exact = has_line(term, r"missing operand")
	term.action("auto_resume=substring; EEP\r", quiet=0.6)
	substring = screen(term).count("sleep 4246") >= 2
	term.action("\x1a", quiet=0.6)
	term.action("auto_resume=; sle\r", quiet=0.6)
	prefix = screen(term).count("sleep 4246") >= 3
	term.action("\x03", quiet=0.6)
	ok = background and exact and substring and prefix and alive_and_responds(term)
	detail = f"bg={background} exact={exact} substring={substring} prefix={prefix}; pantalla: {screen(term)}"
	return finish(term, ok, "" if ok else detail)


#pragma endregion

#pragma region "Main"


def run_one(name):
	"""Ejecuta un test en su propio HOME. Devuelve (nombre, correcto, detalle)."""
	func = globals()["test_" + name]
	home = tempfile.mkdtemp(prefix="42sh-jobs-")
	try:
		ok, detail = func(home)
	except Exception as error:  # Un test que revienta cuenta como fallo, no detiene el resto.
		ok, detail = False, f"excepción: {error!r}"
	finally:
		leftovers = leftover_processes(home)
		if leftovers:
			ok, detail = False, f"quedan procesos: {leftovers}"
			kill_leftovers(home)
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
