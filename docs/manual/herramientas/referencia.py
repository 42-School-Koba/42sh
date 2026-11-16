"""Genera la referencia (builtins, opciones y variables) a partir de datos/ y del propio 42sh,
y comprueba que cubre todo lo que el shell tiene.

En los ficheros de datos, cada builtin, opción o variable es un apartado "### nombre". A cada
builtin se le añade su sinopsis (help -s) y a cada opción su valor por defecto, los dos sacados
del binario, así que no se pueden quedar atrás.
"""

import os
import re
import subprocess

_APARTADO = re.compile(r"^### +(\S+)", re.M)


def _shell(shell, orden, interactivo=False):
	entorno = {"HOME": "/nonexistent", "PATH": "/usr/bin:/bin", "TERM": "dumb", "LANG": "C.UTF-8", "PS1": "", "PS2": ""}
	argumentos = [shell, "-i", "-c", orden] if interactivo else [shell, "-c", orden]
	proceso = subprocess.run(argumentos, env=entorno, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, timeout=30)
	return proceso.stdout


def _opciones(shell, interactivo):
	valores = {}
	for linea in _shell(shell, "set -o; shopt", interactivo).splitlines():
		partes = linea.split()
		if len(partes) == 2:
			valores[partes[0]] = partes[1] == "on"
	return valores


def _nombres(texto):
	return set(_APARTADO.findall(texto))


def builtins(shell, texto):
	def sinopsis(match):
		nombre = match.group(1)
		ayuda = _shell(shell, f"help -s -- '{nombre}'").strip()
		ayuda = ayuda.split(": ", 1)[1] if ": " in ayuda else ayuda
		return f"{match.group(0)}\n\n```text\n{ayuda}\n```\n"
	return _APARTADO.sub(sinopsis, texto)


def opciones(shell, texto):
	normal = _opciones(shell, False)
	interactivo = _opciones(shell, True)

	def valor(match):
		nombre = match.group(1)
		if nombre not in normal:
			return match.group(0)
		def palabra(activa):
			return "activada" if activa else "desactivada"
		linea = f"Por defecto, {palabra(normal[nombre])}"
		if interactivo.get(nombre) != normal[nombre]:
			linea += f"; en modo interactivo, {palabra(interactivo[nombre])}"
		return f"{match.group(0)}\n\n<p class=\"por-defecto\">{linea}.</p>\n"
	return _APARTADO.sub(valor, texto)


def cobertura(shell, datos, paginas):
	"""Devuelve la lista de lo que falta o sobra en la referencia."""
	errores = []

	def comparar(que, del_shell, documentados, sobran=True):
		for nombre in sorted(del_shell - documentados):
			errores.append(f"{que}: falta {nombre}")
		if sobran:
			for nombre in sorted(documentados - del_shell):
				errores.append(f"{que}: {nombre} no existe en 42sh")

	comparar("builtins", set(_shell(shell, "compgen -b").split()), _nombres(datos["builtins"]))
	opciones_shell = set(_opciones(shell, False))
	comparar("opciones", opciones_shell, _nombres(datos["opciones"]))
	variables = set(_shell(shell, "compgen -v").split()) | set(_shell(shell, "compgen -v", True).split())
	for linea in _shell(shell, "help variables").splitlines():
		partes = linea.split()
		if partes and re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", partes[0]) and linea.startswith("    ") and not linea.startswith("    \t"):
			variables.add(partes[0])
	variables.discard("Common")
	comparar("variables", variables, _nombres(datos["variables"]), sobran=False)
	texto = "\n".join(paginas)
	for palabra in _shell(shell, "compgen -k").split():
		if f"`{palabra}`" not in texto and f"`{palabra} " not in texto:
			errores.append(f"palabras reservadas: {palabra} no sale en el manual")
	return errores


def generar(shell, carpeta_datos, carpeta_salida):
	datos = {}
	for nombre in ("builtins", "opciones", "variables"):
		with open(os.path.join(carpeta_datos, nombre + ".md"), encoding="utf-8") as fichero:
			datos[nombre] = fichero.read()
	salidas = {
		"builtins": builtins(shell, datos["builtins"]),
		"opciones": opciones(shell, datos["opciones"]),
		"variables": datos["variables"],
	}
	for nombre, texto in salidas.items():
		with open(os.path.join(carpeta_salida, nombre + ".md"), "w", encoding="utf-8") as fichero:
			fichero.write(texto)
	return datos
