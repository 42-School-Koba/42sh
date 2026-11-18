# Tests

Pruebas de 42sh. La referencia es bash 5.2: casi todo se comprueba ejecutando lo mismo en los dos shells y comparando el resultado. Cada runner explica en su cabecera las opciones y el formato que usa; aquí está lo necesario para saber qué hay y cómo lanzarlo.

| Batería | Qué prueba | Cómo se lanza |
| --- | --- | --- |
| [`parser/`](parser/) | Lexer y parser: validez sintáctica contra `bash -n`, mensajes de error de sintaxis, tokens y AST | `make test` (con `shell/`) o `tests/parser/run.sh` |
| [`shell/`](shell/) | Ejecución, redirecciones, expansiones, builtins, trabajos, trampas... comparados con bash | `make test` o `tests/shell/run.sh` |
| [`editor/`](editor/) | Editor de línea (emacs, vi, historial, Ctrl+R, autocompletado) en un terminal emulado | `make test_editor` |
| [`jobs/`](jobs/) | Control de trabajos y señales en un terminal emulado | `make test_jobs` |
| [`valgrind/`](valgrind/) | Las cuatro baterías anteriores con 42sh bajo valgrind, y 42sh bajo valgrind para probarlo a mano | `make test_valgrind` y `make leaks` |
| [`fuzz/`](fuzz/) | Fuzzing del parser, de las expansiones y del ejecutor | `make fuzz`, `make afl` y `tests/fuzz/run.sh` |
| [`evaluacion/`](evaluacion/) | La hoja de evaluación supuesta (`hoja.md`), con las pruebas para copiar y pegar, y el ensayo de la defensa ([`README.md`](evaluacion/README.md)) | A mano: `tests/evaluacion/lanzar.sh` |
| [`docs/manual/`](../docs/manual/) | Los ejemplos del manual, ejecutados en 42sh, y que cubre todos los builtins, opciones y variables | `make docs` |

Todas usan `./42sh` de la raíz salvo que se indique otro binario con `SH42=ruta`, y corren los casos en paralelo: `JOBS=N` fija cuántos a la vez (por defecto, los núcleos de la máquina) y `JOBS=1` los ejecuta en serie. `make test_asan` pasa `parser/` y `shell/` con `42sh-asan` (AddressSanitizer y UBSan).

## Requisitos

- `parser/`, `shell/`: bash y las herramientas habituales (coreutils, grep, sed).
- `editor/`, `jobs/`: un entorno virtual de Python con el emulador de terminal [pyte](https://github.com/selectel/pyte), en `tests/editor/venv` (no se sube):
  ```bash
  python3 -m venv tests/editor/venv && tests/editor/venv/bin/pip install pyte wcwidth
  ```
  Algunos tests del editor cuentan las escrituras por tecla con `strace`.
- `valgrind/`: valgrind, además de lo anterior.
- `fuzz/`: clang con libFuzzer (necesita `libstdc++-14-dev`, la del GCC que elige clang) y, para el ejecutor, AFL++ (`sudo apt install afl++`) y `unshare`.

## `parser/` y `shell/`: casos comparados con bash

Las dos usan el mismo runner, [`parser/run.sh`](parser/run.sh), sobre los ficheros `.txt` de su carpeta `casos/`:

```bash
tests/shell/run.sh                                  # todos los casos del shell
tests/shell/run.sh tests/shell/casos/arrays.txt     # un fichero
tests/shell/run.sh -v                               # con las diferencias de los que fallan
tests/shell/run.sh -k                               # conserva el directorio de los que fallan
```

Un fichero de casos empieza con una descripción libre, y cada caso, con una cabecera:

```
@ salida: código de salida de una orden que no existe
doesnotexist
echo $?
```

El tipo (`salida`, `sintaxis`, `tokens`, `ast` o `mejora`) dice qué se compara. El modo (`c`, `script` o `stdin`) dice cómo recibe 42sh el cuerpo: `-c`, un fichero o la entrada estándar. Con `gen`, el cuerpo es una orden de bash que genera la entrada. Cada caso se ejecuta en su propio directorio temporal, y en los mensajes de bash se cambia `bash:` por `42sh:`. Un crash, un timeout (`TIMEOUT`, 5 s por defecto) o un informe de ASan hacen fallar el caso.

Los casos de tipo `mejora` (`shell/casos/mejoras.txt`) son lo que 42sh hace distinto de bash a propósito: llevan la salida esperada escrita en el propio caso, detrás de `@@`, y cada uno tiene su explicación en [`docs/manual/paginas/mejoras.md`](../docs/manual/paginas/mejoras.md).

Algunos ficheros salen de las hojas de evaluación antiguas ([`evaluacion/`](evaluacion/)): `shell/casos/basicos.txt`, `redirecciones.txt`, `builtins.txt`, `modulos.txt` y `parser/casos/evaluacion.txt`.

## `editor/` y `jobs/`: terminal emulado

[`editor/term.py`](editor/term.py) abre 42sh en un pseudo-terminal, le manda teclas y lee la pantalla con pyte. Cada test tiene su terminal y su `HOME` temporal, así que el historial del usuario no se toca.

```bash
tests/editor/venv/bin/python tests/editor/run.py              # todos
tests/editor/venv/bin/python tests/editor/run.py -v cortes_vi  # uno, con detalle
tests/editor/venv/bin/python tests/jobs/run.py
```

`jobs/` no compara con bash, porque la pantalla tiene PID y tiempos: busca los mensajes de bash (`[1]+  Stopped`) y comprueba que el shell sigue respondiendo y que no queda ningún proceso vivo.

Al probar el modo vi de bash a mano en el arnés, hay que separar `Esc` de la tecla siguiente más de medio segundo: bash los junta en una tecla Meta.

## `valgrind/`: memoria

[`valgrind/run.sh`](valgrind/run.sh) pasa las baterías con 42sh bajo valgrind, con las mismas opciones que [`valgrind/leaks`](valgrind/leaks) (`--leak-check=full --show-leak-kinds=all --track-fds=yes --trace-children=yes`), y revisa el informe de cada proceso: falla por cualquier error de memoria, por cualquier bloque sin liberar (también los alcanzables, que LeakSanitizer no ve) y por cualquier descriptor abierto al salir.

```bash
make test_valgrind                  # las cuatro baterías, unos 3 minutos
tests/valgrind/run.sh parser shell  # las dos rápidas, minuto y medio
make leaks                          # 42sh interactivo bajo valgrind, para probarlo a mano
make leaks ARGS="-c 'ls | wc -l'"   # con argumentos (un $ se escribe $$, por make)
tests/valgrind/leaks script.sh      # lo mismo sin make, con los argumentos tal cual
```

[`valgrind/leaks`](valgrind/leaks) no compara nada: lanza `./42sh` bajo valgrind con esas opciones y las supresiones de abajo, y al salir de cada proceso escribe lo que haya encontrado. Si no escribe nada, no hay fugas, errores ni descriptores abiertos.

Lo que cuenta son las líneas `procesos limpios`: algunos casos fallan solo bajo valgrind porque dependen del tiempo (Ctrl+Z, señales, trazas), y entonces el resultado general sale con error aunque la memoria esté limpia. Los informes que fallan se copian a `valgrind/fallos/`.

Las supresiones, [`programas.supp`](valgrind/programas.supp), quitan los avisos de los programas que lanza 42sh (`ls`, `grep`, `cat`...), que valgrind también vigila con `--trace-children=yes`. Así, cualquier aviso que quede es de 42sh. Las usan `valgrind/leaks`, `valgrind/run.sh` y `tests/evaluacion/lanzar.sh`. Incluyen las comprobaciones que añadió valgrind 3.21 (`aligned_alloc` y `realloc` con tamaño 0, que hacen saltar a `cat`): un valgrind anterior no conoce esos tipos y no arranca con este fichero (`FATAL ... unknown tool suppression type`), así que con él hay que quitar esas entradas.

## `fuzz/`: fuzzing

| Objetivo | Qué prueba | Binario |
| --- | --- | --- |
| `parser` | Lexer y parser con entradas al azar ([`parser.c`](fuzz/parser.c)) | `42sh-fuzz` (libFuzzer, `make fuzz`) |
| `expand` | Expansiones, aritmética y patrones ([`expand.c`](fuzz/expand.c)) | `42sh-fuzz-expand` (libFuzzer, `make fuzz`) |
| `exec` | El shell entero, ejecutando scripts al azar | `42sh-afl` (AFL++, `make afl`) |

```bash
tests/fuzz/run.sh parser 600            # 10 minutos del parser
JOBS=8 tests/fuzz/run.sh expand 600     # las expansiones, 8 procesos
tests/fuzz/run.sh exec 28800            # el ejecutor, 8 horas
tests/fuzz/run.sh exec tests/fuzz/fallos/exec-...   # reproduce un fallo del ejecutor
./42sh-fuzz tests/fuzz/fallos/<fichero>             # reproduce uno del parser
```

Los fuzzers de libFuzzer se compilan con `-DSH42_FUZZ`, que deja sin ejecutar las sustituciones de comandos y de procesos. El ejecutor se compila con `-DSH42_SANDBOX` ([`src/internal/sandbox.c`](../src/internal/sandbox.c): sin `execve`, 64 procesos como mucho, `kill` solo a sus trabajos) y corre dentro de `unshare`, con usuario, PID, montajes y red propios y `tmpfs` sobre `/tmp` y `/home`. Así, un `rm -rf` o un `kill -1` al azar no salen de ahí. El estado de AFL queda en `fuzz/afl/` y la vuelta siguiente sigue donde lo dejó la anterior.

Los corpus se llenan la primera vez con los casos de `parser/` y `shell/` y con [`semillas-exec.txt`](fuzz/semillas-exec.txt). Los fallos se guardan en `fuzz/fallos/`.

Otras dos pruebas:
- [`fuzz/extglob.py`](fuzz/extglob.py) compara extglob (`[[ ]]`, `case`, `#`, `##`, `%`, `%%`) con un comparador de referencia por fuerza bruta: `tests/fuzz/extglob.py ./42sh bash` (`-n` casos, `-s` semilla, `-v` diferencias).
- [`fuzz/historial.py`](fuzz/historial.py) compara la expansión del historial con bash: líneas al azar con eventos, palabras, modificadores, comillas y sustituciones, expandidas con `history -p` sobre el mismo historial: `tests/fuzz/historial.py ./42sh bash` (`-H` para hacerlo tras `set -H`, `-n` casos, `-s` semilla, `-v` diferencias).
- [`editor/fuzz.py`](editor/fuzz.py) manda teclas al azar al editor de `42sh-asan`: `tests/editor/venv/bin/python tests/editor/fuzz.py 600`, con `SEED=N` para repetir una ronda. Los fallos se guardan en `editor/fallos/`.

## Lo que no se sube

El `.gitignore` deja fuera lo que se genera al probar: `parser/fallos/`, `editor/fallos/`, `valgrind/fallos/`, `fuzz/fallos/`, los corpus (`fuzz/corpus*/`), el estado de AFL (`fuzz/afl/`) y el entorno virtual (`editor/venv/`).
