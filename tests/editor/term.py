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


	def resize(self, lines=None, columns=None):
		"""Como xterm, el cursor no queda fuera de la pantalla al estrecharla."""
		super().resize(lines, columns)
		self.cursor.x = min(self.cursor.x, self.columns - 1)


class ReflowScreen(XtermScreen):
	"""Recoloca el texto al cambiar el ancho, como Windows Terminal, VTE o kitty.

	Cada fila que el terminal ha partido por llegar al margen sigue en la siguiente, y al cambiar
	el tamaño las filas así unidas se vuelven a partir con el ancho nuevo. El cursor sigue sobre
	el mismo carácter y la pantalla se llena desde arriba, salvo que el cursor no quepa."""

	def __init__(self, columns, lines):
		super().__init__(columns, lines)
		self.soft = set()

	def draw(self, data):
		for char in data:
			if pyte.modes.DECAWM in self.mode:
				wide_at_edge = wcwidth(char) == 2 and self.cursor.x == self.columns - 1
				if self.cursor.x == self.columns or wide_at_edge:
					self.soft.add(self.cursor.y)
			super().draw(char)

	def index(self):
		top, bottom = self.margins or pyte.screens.Margins(0, self.lines - 1)
		if self.cursor.y == bottom:
			self.soft = {y - 1 for y in self.soft if top < y <= bottom} | {y for y in self.soft if y < top}
		super().index()

	def erase_in_line(self, how=0, *args, **kwargs):
		if how in (0, 2):
			self.soft.discard(self.cursor.y)
		super().erase_in_line(how, *args, **kwargs)

	def erase_in_display(self, how=0, *args, **kwargs):
		if how == 0:
			self.soft = {y for y in self.soft if y < self.cursor.y}
		elif how in (2, 3):
			self.soft = set()
		super().erase_in_display(how, *args, **kwargs)

	def resize(self, lines=None, columns=None):
		lines = lines or self.lines
		columns = columns or self.columns
		if lines == self.lines and columns == self.columns:
			return

		# Las líneas lógicas, con una casilla por columna ("" tras un carácter ancho), y dónde
		# está el cursor en ellas
		logical, current = [], []
		cursor_line, cursor_offset = 0, 0
		for y in range(self.lines):
			row = self.buffer[y]
			cells = [row[x].data for x in range(self.columns)]
			if y == self.cursor.y:
				cursor_line, cursor_offset = len(logical), len(current) + min(self.cursor.x, self.columns)
			if y in self.soft:
				current += cells
				continue
			while cells and cells[-1] in (" ", ""):
				cells.pop()
			logical.append(current + cells)
			current = []
		if current:
			logical.append(current)
		while len(logical) > cursor_line + 1 and not logical[-1]:
			logical.pop()

		# Se vuelven a partir con el ancho nuevo
		rows, soft = [], set()
		cursor = (0, 0)
		for index, cells in enumerate(logical):
			row, col = [], 0
			if index == cursor_line and cursor_offset == 0:
				cursor = (len(rows), 0)
			for offset, data in enumerate(cells):
				if data == "":
					continue
				width = max(wcwidth(data[0]), 1)
				if col + width > columns:
					soft.add(len(rows))
					rows.append(row)
					row, col = [], 0
				if index == cursor_line and offset == cursor_offset:
					cursor = (len(rows), col)
				row.append(data)
				if width == 2:
					row.append("")
				col += width
			if index == cursor_line and cursor_offset >= len(cells):
				extra = col + cursor_offset - len(cells)
				while extra >= columns:
					soft.add(len(rows))
					rows.append(row)
					row, extra = [], extra - columns
				cursor = (len(rows), extra)
			rows.append(row)

		drop = max(0, len(rows) - lines, cursor[0] - lines + 1)
		rows = rows[drop:]
		self.buffer.clear()
		for y, row in enumerate(rows):
			for x, data in enumerate(row):
				self.buffer[y][x] = self.default_char._replace(data=data)
		self.soft = {y - drop for y in soft if y >= drop}
		self.lines, self.columns = lines, columns
		self.set_margins()
		self.cursor.y, self.cursor.x = cursor[0] - drop, min(cursor[1], columns - 1)
		self.dirty.update(range(lines))


class Term:
	"""Un shell en un pseudo-terminal de <cols> x <rows>."""

	def __init__(self, argv, cols, rows, home, strace_log=None, reflow=False):
		screen_class = ReflowScreen if reflow else XtermScreen
		self.screen = screen_class(cols, rows)
		self.stream = pyte.ByteStream(self.screen)
		self.bracketed_paste = False
		self.clipboard = []
		self.bytes_out = 0
		self.reports = 0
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
		self.reports += data.count(b"\x1b[6n")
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

	def shell_pid(self):
		"""El PID del shell: con strace, su hijo."""
		if not self.strace_log:
			return self.pid
		try:
			with open(f"/proc/{self.pid}/task/{self.pid}/children") as children:
				pids = children.read().split()
		except OSError:
			return None
		return int(pids[0]) if pids else None

	def wait_reading(self, limit=10.0):
		"""Espera a que el shell esté bloqueado esperando una tecla (pselect6 o read sobre el
		descriptor 0): todo lo que tenía que escribir ya está escrito. Con la máquina cargada,
		un rato de silencio no basta para saberlo."""
		deadline = time.monotonic() + limit
		while time.monotonic() < deadline:
			self.pump(quiet=0.01, limit=0.05)
			pid = self.shell_pid()
			try:
				with open(f"/proc/{pid}/syscall") as syscall:
					fields = syscall.read().split()
			except (OSError, TypeError):
				return False
			# 270 es pselect6 con nfds 1 (solo el 0) y 0 es read del descriptor 0
			if len(fields) > 1 and (fields[0], fields[1]) in (("270", "0x1"), ("0", "0x0")):
				return True
		return False

	def measured(self, name, data, quiet=0.25):
		"""Como action, pero apunta el intervalo para contar después sus write() con strace. El
		intervalo va de un momento en que el shell espera una tecla al siguiente, así no entran
		escrituras de la tecla anterior ni se escapan las de esta."""
		self.wait_reading()
		start = time.time()
		result = self.action(data, quiet=quiet)
		self.wait_reading()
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
