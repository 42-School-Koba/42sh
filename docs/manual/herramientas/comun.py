"""Lo que comparten la web (MkDocs) y el PDF: extensiones de Markdown y retoques del HTML."""

import re

# Nombres de las teclas en español; las flechas, con su símbolo
TECLAS = {
	"control": "Ctrl",
	"alt": "Alt",
	"home": "Inicio",
	"end": "Fin",
	"delete": "Supr",
	"backspace": "Retroceso",
	"space": "Espacio",
	"tab": "Tab",
	"escape": "Esc",
	"enter": "Intro",
	"underscore": "_",
	"arrow-left": "←",
	"arrow-right": "→",
	"arrow-up": "↑",
	"arrow-down": "↓",
}

EXTENSIONES = [
	"tables",
	"admonition",
	"attr_list",
	"md_in_html",
	"toc",
	"pymdownx.superfences",
	"pymdownx.highlight",
	"pymdownx.keys",
]

CONFIG = {
	"pymdownx.highlight": {"use_pygments": False},
	"pymdownx.keys": {"key_map": TECLAS, "strict": False},
	"toc": {"permalink": False, "toc_depth": 3},
}

# Bloques de terminal: las líneas que empiezan por "$ " o por "42sh> " son órdenes, las que
# siguen a una orden y empiezan por "> " son su continuación, y el resto es la salida
_BLOQUE = re.compile(r"(<pre[^>]*><code[^>]*>)(.*?)(</code></pre>)", re.S)
_PROMPTS = ("$ ", "42sh&gt; ")


def _terminal(match):
	lineas = match.group(2).split("\n")
	if not any(linea.startswith(_PROMPTS) for linea in lineas):
		return match.group(0)
	salida = []
	en_orden = False
	for linea in lineas:
		prompt = next((p for p in _PROMPTS if linea.startswith(p)), None)
		if prompt is None and en_orden and linea.startswith("&gt; "):
			prompt = "&gt; "
		if prompt is not None:
			salida.append(f'<span class="prompt">{prompt}</span><span class="orden">{linea[len(prompt):]}</span>')
			en_orden = True
		elif linea:
			salida.append('<span class="salida">' + linea + "</span>")
			en_orden = False
		else:
			salida.append("")
			en_orden = False
	return match.group(1).replace("<pre", '<pre data-terminal="1"', 1) + "\n".join(salida) + match.group(3)


def retocar(contenido):
	return _BLOQUE.sub(_terminal, contenido)
