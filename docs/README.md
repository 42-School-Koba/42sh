# Documentación

| Fichero | Qué es |
| --- | --- |
| [`42sh.pdf`](42sh.pdf) | **El manual de 42sh**: cómo usarlo, el lenguaje, la referencia de builtins, opciones y variables, cómo está hecho y cómo se prueba. Se genera con `make docs`, que también deja la web en `docs/manual/web` |
| [`manual/`](manual/) | Las fuentes del manual: las páginas en Markdown (`paginas/`), los datos de la referencia (`datos/`), y las herramientas que lo construyen y comprueban sus ejemplos contra 42sh (`herramientas/`) |
| [`Mejoras.md`](Mejoras.md) | Lo que 42sh hace distinto de bash a propósito, agrupado por temas: donde bash se cae, se cuelga, da un resultado erróneo o muestra basura, y donde se aparta de POSIX. Cada apartado tiene sus casos en `tests/shell/casos/mejoras.txt`, y es también el capítulo *Mejoras sobre bash* del manual |
| [`42sh 5.0.pdf`](42sh%205.0.pdf) | El enunciado, versión 5.0 |
| [`evaluacion/`](evaluacion/) | La hoja de evaluación supuesta (`hoja.md`, con las pruebas para copiar y pegar), hecha con las dos hojas antiguas de la intra y el enunciado, porque la real no se ve hasta entregar; y el ensayo de la defensa, con sus scripts |

Las pruebas automáticas se explican en [`tests/README.md`](../tests/README.md).

## El manual

```bash
make docs       # comprueba y construye docs/42sh.pdf y docs/manual/web
```

La primera vez crea un entorno virtual en `docs/manual/venv` con MkDocs y WeasyPrint (`docs/manual/requisitos.txt`). Antes de construir nada:

- Genera la referencia a partir de `datos/` y del propio `./42sh`: la sinopsis de cada builtin sale de `help -s` y el valor por defecto de cada opción, de `set -o` y `shopt`.
- Comprueba la cobertura: cada builtin, cada opción y cada variable que da el shell (`compgen -b`, `set -o`, `shopt`, `compgen -v`, `help variables`) tiene que estar descrita, y cada palabra reservada tiene que salir en alguna página.
- Ejecuta los ejemplos. Un bloque ```` ```consola ```` es una sesión: las líneas con `$ ` son órdenes (`> ` las continúa) y el resto, la salida que tienen que dar en un 42sh interactivo sin terminal. En ```` ```consola-aprox ```` cualquier número vale por otro (PID, tiempos). Los bloques de una página comparten directorio.

Si algo falla, lo dice con el fichero y la línea, y no construye. Para escribir una página nueva, se añade en `paginas/` y en el `nav` de `manual/mkdocs.yml`; el PDF sigue el mismo orden.
