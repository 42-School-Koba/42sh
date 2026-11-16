"""Comprueba los ejemplos del manual contra 42sh.

Un bloque ```consola es una sesión: las líneas que empiezan por "$ " son órdenes (con "> " las
que las continúan) y el resto, la salida que tienen que dar. Las órdenes de cada bloque se
ejecutan juntas en un 42sh interactivo sin terminal (los mensajes salen como en un terminal, sin
número de línea), con un HOME vacío, y su salida, con la de errores mezclada, tiene que ser la
del bloque. Los bloques de una página se ejecutan en orden en el mismo directorio, que empieza
vacío: los ficheros que crea uno los ve el siguiente, como al seguir la página en un terminal. En un bloque ```consola-aprox cualquier número vale por
cualquier otro (PID, tiempos, tamaños). Los demás bloques no se comprueban.

Uso:	ejemplos.py 42sh fichero.md...
"""

import concurrent.futures
import difflib
import os
import re
import subprocess
import sys
import tempfile

_APERTURA = re.compile(r"^(\s*)```(consola|consola-aprox)\s*$")
_AVISOS = (
	re.compile(r"^42sh: cannot set terminal process group \(\d+\): Inappropriate ioctl for device$"),
	re.compile(r"^42sh: no job control in this shell$"),
)


class Bloque:
	def __init__(self, fichero, linea, aprox, entrada, esperado):
		self.fichero = fichero
		self.linea = linea
		self.aprox = aprox
		self.entrada = entrada
		self.esperado = esperado


def bloques(fichero):
	with open(fichero, encoding="utf-8") as f:
		lineas = f.read().split("\n")
	resultado = []
	i = 0
	while i < len(lineas):
		apertura = _APERTURA.match(lineas[i])
		if not apertura:
			i += 1
			continue
		sangria = apertura.group(1)
		inicio = i + 1
		i += 1
		entrada = []
		esperado = []
		en_orden = False
		while i < len(lineas) and lineas[i].strip() != "```":
			linea = lineas[i][len(sangria):] if lineas[i].startswith(sangria) else lineas[i].lstrip()
			if linea.startswith("$ "):
				entrada.append(linea[2:])
				en_orden = True
			elif en_orden and linea.startswith("> "):
				entrada.append(linea[2:])
			else:
				esperado.append(linea)
				en_orden = False
			i += 1
		resultado.append(Bloque(fichero, inicio, apertura.group(2) == "consola-aprox", entrada, esperado))
		i += 1
	return resultado


def ejecutar(shell, bloque, directorio):
	casa = os.path.join(directorio, "casa")
	trabajo = os.path.join(directorio, "trabajo")
	binarios = os.path.join(directorio, "bin")
	for carpeta in (casa, trabajo, binarios):
		os.makedirs(carpeta, exist_ok=True)
	if not os.path.exists(os.path.join(binarios, "42sh")):
		os.symlink(os.path.abspath(shell), os.path.join(binarios, "42sh"))
	entorno = {
		"HOME": casa,
		"PATH": f"{binarios}:/usr/local/bin:/usr/bin:/bin",
		"TERM": "dumb",
		"LANG": "C.UTF-8",
		"PS1": "",
		"PS2": "",
		"USER": "usuario",
		"LOGNAME": "usuario",
	}
	# Cada bloque empieza con el historial vacío
	historial = os.path.join(casa, ".42sh_history")
	if os.path.exists(historial):
		os.remove(historial)
	try:
		proceso = subprocess.run(
			["42sh", "-i"], input="\n".join(bloque.entrada) + "\n", cwd=trabajo, env=entorno,
			stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30, text=True,
			executable=os.path.join(binarios, "42sh"),
		)
		salida = proceso.stdout.split("\n")
	except subprocess.TimeoutExpired:
		return ["(tiempo agotado)"]
	while salida and any(aviso.match(salida[0]) for aviso in _AVISOS):
		salida.pop(0)
	while salida and salida[-1] == "":
		salida.pop()
	if salida and salida[-1] == "exit":
		salida.pop()
	return salida


def ejecutar_pagina(shell, lista):
	with tempfile.TemporaryDirectory(prefix="42sh-manual-") as directorio:
		return [ejecutar(shell, bloque, directorio) for bloque in lista]


def normalizar(lineas, aprox):
	lineas = list(lineas)
	while lineas and lineas[-1] == "":
		lineas.pop()
	if aprox:
		lineas = [re.sub(r"\d+", "N", linea) for linea in lineas]
	return lineas


def comprobar(shell, ficheros, mostrar=print):
	paginas = [bloques(fichero) for fichero in ficheros]
	todos = [bloque for lista in paginas for bloque in lista]
	fallos = 0
	with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as hilos:
		salidas = [salida for lista in hilos.map(lambda lista: ejecutar_pagina(shell, lista), paginas) for salida in lista]
	for bloque, salida in zip(todos, salidas):
		esperado = normalizar(bloque.esperado, bloque.aprox)
		obtenido = normalizar(salida, bloque.aprox)
		if esperado == obtenido:
			continue
		fallos += 1
		mostrar(f"{bloque.fichero}:{bloque.linea}: el ejemplo no da lo que muestra")
		for linea in difflib.unified_diff(esperado, obtenido, "manual", "42sh", lineterm=""):
			mostrar("    " + linea)
	mostrar(f"ejemplos: {len(todos) - fallos} de {len(todos)} bien")
	return fallos


if __name__ == "__main__":
	if len(sys.argv) < 3:
		print(__doc__.strip().split("\n")[-1], file=sys.stderr)
		sys.exit(2)
	sys.exit(1 if comprobar(sys.argv[1], sys.argv[2:]) else 0)
