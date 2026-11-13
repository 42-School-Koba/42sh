"""Terminal emulado para probar el editor de línea de 42sh.

Lanza el shell en un pseudo-terminal y pinta su salida con pyte, corregido para
que se comporte como xterm, VTE y el terminal de VS Code con los caracteres
anchos. Opcionalmente lo ejecuta bajo strace para contar las llamadas a write().
"""

import base64
import fcntl
import os
import re
import select
import signal
import struct
import termios
import time

import pyte
from wcwidth import wcwidth


class XtermScreen(pyte.Screen):
	"""Pasa a la fila siguiente un carácter ancho que no cabe en la última columna, como xterm."""

	def draw(self, data):
		for char in data:
			if wcwidth(char) == 2 and self.cursor.x == self.columns - 1 and pyte.modes.DECAWM in self.mode:
				self.carriage_return()
				self.linefeed()
			super().draw(char)
			self._fix_wide(self.cursor.y)
			if self.cursor.y:
				self._fix_wide(self.cursor.y - 1)

	def _fix_wide(self, y):
		"""Como xterm, escribir sobre una mitad de un carácter ancho borra las dos.

		pyte deja la otra mitad huérfana y luego falla al mostrar la fila."""
		line = self.buffer[y]
		# pyte une un combinante detrás de un carácter ancho a su mitad derecha; xterm, al carácter
		for x in range(1, self.columns):
			left, cell = line[x - 1], line[x]
			if left.data and wcwidth(left.data[0]) == 2 and cell.data and wcwidth(cell.data[0]) == 0:
				line[x - 1] = left._replace(data=left.data + cell.data)
				line[x] = cell._replace(data="")
		for x in range(self.columns):
			cell = line[x]
			left_is_wide = x > 0 and line[x - 1].data and wcwidth(line[x - 1].data[0]) == 2
			if cell.data == "" and not left_is_wide:
				line[x] = cell._replace(data=" ")
			elif cell.data and wcwidth(cell.data[0]) == 2 and (x + 1 >= self.columns or line[x + 1].data != ""):
				line[x] = cell._replace(data=" ")


class Term:
	"""Un shell en un pseudo-terminal de <cols> x <rows>."""

	def __init__(self, argv, cols, rows, home, strace_log=None):
		self.screen = XtermScreen(cols, rows)
		self.stream = pyte.ByteStream(self.screen)
		self.bracketed_paste = False
		self.clipboard = []
		self.bytes_out = 0
		self.strace_log = strace_log
		self.marks = []

		if strace_log:
			argv = ["/usr/bin/strace", "-f", "-ttt", "-e", "trace=write", "-o", strace_log] + list(argv)

		master, slave = os.openpty()
		fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
		env = {
			"TERM": "xterm-256color", "HOME": home, "LANG": "C.UTF-8", "LC_ALL": "C.UTF-8",
			"PATH": "/usr/bin:/bin", "COLUMNS": str(cols), "LINES": str(rows),
		}
		# Con el binario de ASan, los informes pueden ir a un fichero en lugar de a la pantalla
		if "ASAN_OPTIONS" in os.environ:
			env["ASAN_OPTIONS"] = os.environ["ASAN_OPTIONS"]
		pid = os.fork()
		if pid == 0:
			os.close(master)
			os.login_tty(slave)
			os.execve(argv[0], argv, env)
		os.close(slave)
		self.pid = pid
		self.fd = master
		self.exited = False
		self.status = None
		self.screen.write_process_input = lambda data: os.write(self.fd, data.encode())

	#pragma region "Entrada y salida"

	def _feed(self, data):
		# El modo de bracketed paste no lo sigue pyte: se detecta en la salida.
		for match in re.finditer(rb"\x1b\[\?2004([hl])", data):
			self.bracketed_paste = match.group(1) == b"h"
		# Lo que el shell manda al portapapeles del sistema (OSC 52), que pyte no sigue
		for match in re.finditer(rb"\x1b\]52;c;([A-Za-z0-9+/=]*)\x07", data):
			self.clipboard.append(base64.b64decode(match.group(1)).decode("utf-8", errors="replace"))
		self.bytes_out += len(data)
		self.stream.feed(data)

	def pump(self, quiet=0.25, limit=120.0):
		"""Lee la salida del shell hasta que pasa <quiet> segundos en silencio."""
		start = time.monotonic()
		last = start
		while time.monotonic() - start < limit:
			ready, _, _ = select.select([self.fd], [], [], quiet)
			if not ready:
				break
			try:
				data = os.read(self.fd, 65536)
			except OSError:
				self.exited = True
				break
			if not data:
				self.exited = True
				break
			last = time.monotonic()
			self._feed(data)
		return last

	def send(self, data, chunk=4096):
		if isinstance(data, str):
			data = data.encode()
		for index in range(0, len(data), chunk):
			os.write(self.fd, data[index:index + chunk])
			self.pump(quiet=0.0005, limit=0.5)

	def action(self, data, quiet=0.25):
		"""Envía teclas y espera a que la salida se calme. Devuelve segundos y bytes escritos por el shell."""
		before = self.bytes_out
		start = time.monotonic()
		self.send(data)
		last = self.pump(quiet=quiet)
		return max(0.0, last - start), self.bytes_out - before

	def paste(self, text, quiet=0.4):
		"""Pega texto como un terminal real: entre ESC[200~ y ESC[201~ si el shell lo ha activado."""
		if self.bracketed_paste:
			text = "\x1b[200~" + text + "\x1b[201~"
		return self.action(text, quiet=quiet)

	def resize(self, cols, rows, quiet=0.4):
		"""Cambia el tamaño como un terminal real: el núcleo manda SIGWINCH al shell."""
		self.screen.resize(rows, cols)
		fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
		self.pump(quiet=quiet)

	def kill(self, sig, quiet=0.4):
		"""Manda una señal al shell, como kill desde otro terminal."""
		os.kill(self.pid, sig)
		self.pump(quiet=quiet)

	def measured(self, name, data, quiet=0.25):
		"""Como action, pero apunta el intervalo para contar después sus write() con strace."""
		start = time.time()
		result = self.action(data, quiet=quiet)
		self.marks.append((name, start, time.time()))
		return result

	#pragma endregion

	#pragma region "Pantalla"

	def cursor(self):
		return (self.screen.cursor.y, self.screen.cursor.x)

	def lines(self):
		return self.screen.display

	def text(self):
		"""Toda la pantalla seguida, sin separar filas, para buscar líneas que ocupan varias filas."""
		return "".join(self.screen.display)

	#pragma endregion

	#pragma region "Final"

	def close(self, keys="exit\r", wait=3.0):
		"""Termina el shell con <keys> y, si no sale, con SIGKILL."""
		if keys and not self.exited:
			try:
				self.send(keys)
			except OSError:
				pass
			deadline = time.monotonic() + wait
			while time.monotonic() < deadline:
				if self.poll() is not None:
					break
				self.pump(quiet=0.05, limit=0.1)
		if self.status is None:
			try:
				os.kill(self.pid, signal.SIGKILL)
			except ProcessLookupError:
				pass
			try:
				_, status = os.waitpid(self.pid, 0)
				self.status = os.waitstatus_to_exitcode(status)
			except ChildProcessError:
				pass
		os.close(self.fd)

	def poll(self):
		"""Código de salida del shell si ya ha terminado, o None si sigue vivo."""
		if self.status is None:
			try:
				done, status = os.waitpid(self.pid, os.WNOHANG)
			except ChildProcessError:
				return self.status
			if done:
				self.exited = True
				self.status = os.waitstatus_to_exitcode(status)
		return self.status

	def write_counts(self):
		"""Número de write() al terminal (fd 0, 1 y 2) dentro de cada intervalo marcado con measured."""
		counts = {name: 0 for name, _, _ in self.marks}
		if not self.strace_log:
			return counts
		pattern = re.compile(r"^\d+\s+(\d+\.\d+)\s+write\(([0-2]),")
		with open(self.strace_log, encoding="utf-8", errors="replace") as log:
			for line in log:
				match = pattern.match(line)
				if not match:
					continue
				moment = float(match.group(1))
				for name, start, end in self.marks:
					if start <= moment <= end:
						counts[name] += 1
		return counts

	#pragma endregion
