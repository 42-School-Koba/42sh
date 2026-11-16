"""Construye el manual: la web (docs/manual/web, no se sube) y el PDF (docs/42sh.pdf).

Uso:	venv/bin/python herramientas/construir.py 42sh [--sin-pdf] [--sin-web] [--solo-comprobar]

Antes de construir nada genera la referencia, comprueba que cubre todo lo que el shell tiene y
ejecuta los ejemplos: si algo falla, no construye.
"""

import os
import re
import shutil
import subprocess
import sys

HERRAMIENTAS = os.path.dirname(os.path.abspath(__file__))
MANUAL = os.path.dirname(HERRAMIENTAS)
DOCS = os.path.dirname(MANUAL)
PAGINAS = os.path.join(MANUAL, "paginas")
DATOS = os.path.join(MANUAL, "datos")
FUENTES = os.path.join(MANUAL, "build", "paginas")
WEB = os.path.join(MANUAL, "web")
PDF = os.path.join(DOCS, "42sh.pdf")

sys.path.insert(0, HERRAMIENTAS)
import ejemplos  # noqa: E402
import referencia  # noqa: E402


def preparar(shell):
	"""Copia las páginas a build/paginas y añade lo generado."""
	shutil.rmtree(os.path.join(MANUAL, "build"), ignore_errors=True)
	shutil.copytree(PAGINAS, FUENTES)
	datos = referencia.generar(shell, DATOS, FUENTES)
	# Las mejoras se escriben en docs/Mejoras.md, que es también el registro de los casos
	with open(os.path.join(DOCS, "Mejoras.md"), encoding="utf-8") as fichero:
		mejoras = fichero.read()
	with open(os.path.join(FUENTES, "mejoras.md"), "w", encoding="utf-8") as fichero:
		fichero.write(mejoras)
	return datos


def paginas_md():
	resultado = []
	for raiz, _, ficheros in os.walk(FUENTES):
		resultado += [os.path.join(raiz, f) for f in sorted(ficheros) if f.endswith(".md")]
	return sorted(resultado)


def comprobar(shell, datos):
	textos = []
	for ruta in paginas_md():
		with open(ruta, encoding="utf-8") as fichero:
			textos.append(fichero.read())
	errores = referencia.cobertura(shell, datos, textos)
	for error in errores:
		print("cobertura: " + error)
	# Los fallos se muestran con la ruta de la fuente, no la de la copia
	def mostrar(linea):
		print(linea.replace(FUENTES + os.sep, os.path.relpath(PAGINAS) + os.sep))
	fallos = ejemplos.comprobar(shell, paginas_md(), mostrar)
	return not errores and not fallos


def navegacion():
	"""Las páginas en el orden de mkdocs.yml, cada una con su parte: [(parte, fichero)]."""
	orden = []
	parte = None
	with open(os.path.join(MANUAL, "mkdocs.yml"), encoding="utf-8") as fichero:
		dentro = False
		for linea in fichero:
			if linea.startswith("nav:"):
				dentro = True
				continue
			if dentro and linea.strip() and not linea.startswith(" "):
				break
			if not dentro or not linea.strip():
				continue
			seccion = re.match(r"^  - ([^:]+):\s*$", linea)
			pagina = re.match(r"^\s+- (?:[^:]+:\s*)?(\S+\.md)\s*$", linea)
			if seccion:
				parte = seccion.group(1)
			elif pagina:
				orden.append((parte if linea.startswith("    ") else None, pagina.group(1)))
	return orden


def web():
	os.environ["NO_MKDOCS_2_WARNING"] = "1"
	subprocess.run([os.path.join(MANUAL, "venv", "bin", "mkdocs"), "build", "--quiet", "--clean", "-f", os.path.join(MANUAL, "mkdocs.yml")], check=True)
	print(os.path.relpath(WEB))


def pdf():
	import markdown
	from weasyprint import HTML
	from comun import CONFIG, EXTENSIONES, retocar

	titulo = re.compile(r'<h([12]) id="([^"]+)">(.*?)</h\1>', re.S)
	capitulos = []
	for parte, nombre in navegacion():
		with open(os.path.join(FUENTES, nombre), encoding="utf-8") as fichero:
			texto = fichero.read()
		contenido = markdown.markdown(texto, extensions=EXTENSIONES, extension_configs=CONFIG)
		prefijo = nombre[:-3].replace("/", "-")
		# Los id de cada página llevan su nombre delante, para que no se repitan en el PDF,
		# y los enlaces entre páginas pasan a ser enlaces dentro del documento
		contenido = re.sub(r'id="([^"]+)"', lambda m: f'id="{prefijo}-{m.group(1)}"', contenido)
		contenido = re.sub(r'href="#([^"]+)"', lambda m: f'href="#{prefijo}-{m.group(1)}"', contenido)
		contenido = re.sub(r'href="([\w/-]+)\.md#([^"]+)"', lambda m: f'href="#{m.group(1).replace("/", "-")}-{m.group(2)}"', contenido)
		contenido = re.sub(r'href="([\w/-]+)\.md"', lambda m: f'href="#{m.group(1).replace("/", "-")}"', contenido)
		capitulos.append((parte, prefijo, retocar(contenido)))

	indice = ['<nav class="indice"><h1 class="sin-cabecera">Índice</h1><ol>']
	cuerpo = []
	parte_actual = None
	numero_parte = 0
	for parte, prefijo, contenido in capitulos:
		if parte and parte != parte_actual:
			numero_parte += 1
			ident = f"parte-{numero_parte}"
			if parte.startswith("Anexo"):
				etiqueta = ""
			else:
				etiqueta = f'<p class="parte-numero">Parte {numero_parte}</p>'
			cuerpo.append(f'<section class="parte" id="{ident}">{etiqueta}<h1 class="parte-titulo sin-cabecera">{parte}</h1></section>')
			indice.append(f'<li class="parte"><a href="#{ident}">{parte}</a></li>')
		parte_actual = parte
		for nivel, ident, texto in titulo.findall(contenido):
			# Solo los capítulos: con sus apartados, el índice ocupaba ocho páginas
			if nivel == "2": continue
			texto = re.sub(r"<[^>]+>", "", texto)
			indice.append(f'<li class="nivel-{nivel}"><a href="#{ident}">{texto}</a></li>')
		cuerpo.append(f'<section class="capitulo" id="{prefijo}">{contenido}</section>')
	indice.append("</ol></nav>")

	with open(os.path.join(MANUAL, "pdf", "portada.html"), encoding="utf-8") as fichero:
		portada = fichero.read()
	documento = f"""<!doctype html>
<html lang="es"><head><meta charset="utf-8"><title>42sh</title></head>
<body>{portada}{"".join(indice)}{"".join(cuerpo)}</body></html>"""
	with open(os.path.join(MANUAL, "build", "manual.html"), "w", encoding="utf-8") as fichero:
		fichero.write(documento)
	estilos = os.path.join(MANUAL, "pdf", "impresion.css")
	HTML(string=documento, base_url=FUENTES).write_pdf(PDF, stylesheets=[estilos])
	print(os.path.relpath(PDF))


def main():
	argumentos = sys.argv[1:]
	if not argumentos or argumentos[0].startswith("--"):
		print(__doc__.strip().split("\n")[2], file=sys.stderr)
		sys.exit(2)
	shell = os.path.abspath(argumentos[0])
	datos = preparar(shell)
	if not comprobar(shell, datos):
		sys.exit(1)
	if "--solo-comprobar" in argumentos:
		return
	if "--sin-web" not in argumentos:
		web()
	if "--sin-pdf" not in argumentos:
		pdf()


if __name__ == "__main__":
	main()
