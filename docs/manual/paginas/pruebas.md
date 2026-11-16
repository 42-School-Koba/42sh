# Pruebas

Casi todo se prueba ejecutando lo mismo en 42sh y en bash y comparando el resultado. El detalle de cada batería está en `tests/README.md`.

| Batería | Qué prueba | Cómo se lanza |
| --- | --- | --- |
| Parser | Validez sintáctica contra `bash -n`, mensajes de error, tokens y árbol | `make test` |
| Shell | Más de 800 casos de ejecución, redirecciones, expansiones, builtins, trabajos y trampas, comparados con bash | `make test` |
| Editor | Cada tecla de los modos emacs y vi, historial, búsqueda, autocompletado, en un terminal emulado | `make test_editor` |
| Trabajos | ++ctrl+z++, `fg`, `bg`, señales y avisos en un terminal emulado | `make test_jobs` |
| Valgrind | Las cuatro anteriores bajo valgrind: ni fugas, ni bloques alcanzables, ni descriptores abiertos | `make test_valgrind` |
| ASan | Parser y shell con AddressSanitizer y UBSan | `make test_asan` |
| Fuzzing | El parser y las expansiones con libFuzzer, el shell entero con AFL++ | `make fuzz`, `make afl` |
| Manual | Cada ejemplo de este manual, y que cubre todos los builtins, opciones y variables | `make docs` |

## Un caso

Un caso es un trozo de script con una cabecera. El runner lo ejecuta en 42sh y en bash, cada uno en su directorio temporal, y compara la salida, la salida de errores (cambiando `bash:` por `42sh:`) y el código de salida:

```text
@ salida: código de salida de una orden que no existe
doesnotexist
echo $?
```

El tipo dice qué se compara (`salida`, `sintaxis`, `tokens`, `ast`) y el modo cómo recibe 42sh el texto (`-c`, un script o la entrada estándar). Un crash, un tiempo agotado o un aviso de ASan hacen fallar el caso.

Los casos de tipo `mejora` son lo que 42sh hace distinto de bash a propósito: llevan la salida esperada escrita en el propio caso, y cada uno tiene su explicación en [Mejoras sobre bash](mejoras.md).

## Pruebas diferenciales

Además de los casos escritos a mano, dos pruebas generan entradas al azar y las comparan:

- `tests/fuzz/extglob.py` compara los patrones de extglob en `[[ ]]`, `case`, `#`, `##`, `%` y `%%` con un comparador de referencia por fuerza bruta. 42sh coincide en todos los casos; bash falla en unos 9 de cada 1000.
- `tests/fuzz/historial.py` compara la expansión del historial con la de bash (`history -p`): sin ninguna diferencia.

## Fuzzing

Los fuzzers buscan entradas que hagan caer el shell. El del parser y el de las expansiones usan libFuzzer, con las sustituciones de órdenes desactivadas. El del shell entero usa AFL++ con una versión de 42sh en caja de arena (sin `execve`, con un límite de procesos, `kill` solo a sus trabajos) dentro de `unshare`, para que un `rm -rf` al azar no salga de ahí. Un tercero manda teclas al azar al editor.

## Versiones antiguas

42sh se ha probado también en un Ubuntu 22.04 (clang 14, glibc 2.35, valgrind 3.18, bash 5.1): compila sin avisos y las baterías salen limpias bajo valgrind. Por ese valgrind, el Makefile compila con `-gdwarf-4`.
