# 42sh

![42sh](img/42sh.jpg){ .portada }

42sh es una shell para Unix escrita en C desde cero. Toma bash 5.2 como referencia: lo que funciona en bash funciona igual en 42sh, con la misma sintaxis, la misma salida, los mismos códigos de salida y los mismos mensajes de error. Donde bash se cae, pierde datos o muestra basura, 42sh lo hace mejor, y cada una de esas diferencias está explicada en [Mejoras sobre bash](mejoras.md).

Es el proyecto 42sh de la escuela 42 (enunciado 5.0). El enunciado pide una shell estable con un mínimo de funciones; 42sh va mucho más allá, hasta cubrir el lenguaje de bash casi entero.

```consola
$ echo "Hola desde $SH42_VERSION" {1..3} $((6 * 7))
Hola desde 1.0 1 2 3 42
$ for f in uno dos; do printf '%s\n' "${f^^}"; done | sort -r
UNO
DOS
```

## Qué tiene

- **Un editor de línea propio**, con los modos emacs y vi, historial compartido entre sesiones, búsqueda con ++ctrl+r++, deshacer, portapapeles y autocompletado según el contexto.
- **El lenguaje de bash**: comillas, redirecciones, pipelines, todas las expansiones, arrays indexados y asociativos, `[[ ]]` con expresiones regulares, funciones, `case`, `select`, `coproc`, trampas y aritmética.
- **Control de trabajos** completo: ++ctrl+z++, `fg`, `bg`, `jobs`, `wait`, `disown` y los avisos de bash.
- **63 builtins**, con las opciones de bash, y las 30 opciones de `set -o` y 57 de `shopt`.
- **Estabilidad**: ninguna entrada lo hace caer, ni siquiera las que tiran a bash, y no pierde memoria. Lo comprueban más de 1300 casos comparados con bash, valgrind y tres fuzzers.

## Compilar

42sh solo necesita `make` y clang. No enlaza ninguna biblioteca: las capacidades del terminal las lee él mismo de la base de datos terminfo.

```text
make            # compila ./42sh
./42sh          # modo interactivo
make test       # las pruebas comparadas con bash
make docs       # este manual: docs/42sh.pdf y la web en docs/manual/web
```

## Cómo está organizado este manual

1. **Usar 42sh**: arrancarlo, el prompt, el editor, el autocompletado, el historial y los trabajos.
2. **El lenguaje**: lo que se escribe en la línea de órdenes o en un script, de las comillas a los coprocesos.
3. **Referencia**: cada builtin, cada opción y cada variable, generada a partir del propio shell.
4. **Cómo está hecho**: el recorrido de una orden por dentro y la organización del código.
5. **Calidad**: lo que 42sh hace mejor que bash y cómo se prueba.

Los anexos repasan el enunciado punto por punto y reúnen las referencias.

Todos los ejemplos de este manual con el aspecto del de arriba se ejecutan en 42sh al construirlo: si uno deja de dar lo que muestra, el manual no se construye. Las órdenes empiezan por `$` y lo demás es su salida.
