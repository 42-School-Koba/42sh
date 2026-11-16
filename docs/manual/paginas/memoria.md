# Memoria y descriptores

El enunciado es claro: una fuga de memoria o un cierre inesperado valen un 0. 42sh está hecho para que no pueda haber ninguno de los dos, ni en el shell ni en sus hijos.

## Toda la memoria por un sitio

`malloc`, `calloc`, `realloc`, `strdup` y `strndup` pasan por `src/internal/memory.c`, con la opción `--wrap` del enlazador. Si una reserva falla, el shell escribe `xmalloc: cannot allocate N bytes` y sale con 2, como bash. Así ningún `NULL` de esas funciones llega al resto del código, y no hay caminos de error a medio probar.

## La pila de limpieza

Un hijo que termina con `exit` en mitad de una orden (un subshell, un elemento de un pipeline, una sustitución) tiene en el heap memoria que solo los marcos de la pila de C sabían liberar. Para que no quede ni un bloque, lo que vive en el heap mientras se ejecuta otra orden se apunta en una **pila de limpieza** (`inc/internal/cleanup.h`): `cleanup_push` al reservarlo y `cleanup_pop` al liberarlo. `free_and_exit`, la única salida del shell, vacía esa pila y después libera el estado global. Valgrind no ve en ningún proceso ni fugas ni bloques alcanzables.

## Descriptores

Los descriptores que el shell usa por su cuenta están apuntados en un registro (`inc/internal/descriptor.h`):

- El fichero del script, en el 255, como bash.
- Las copias que guardan las redirecciones de un builtin o un compuesto, a partir del 10.
- Las tuberías de las sustituciones y de los coprocesos.

Los del script y las copias se marcan con `O_CLOEXEC`, así que no pasan a los programas que se lanzan; los de una sustitución de procesos solo los recibe la orden a la que van. Si el usuario redirige justo a uno de esos números, el del shell se mueve antes a otro. `free_and_exit` los cierra todos: al salir, el shell no tiene más que 0, 1 y 2, y ningún hijo hereda un descriptor que no ha pedido.

```consola
$ 42sh -c 'ls /proc/self/fd | wc -l'
4
$ printf 'exec 255>salida\necho hola >&255\ncat salida\n' > s.sh; 42sh s.sh
hola
```

`ls` ve sus tres descriptores y el del directorio que lee; nada del shell. En el segundo ejemplo, el script redirige al 255, que es donde 42sh lo lee: el shell aparta su descriptor y el 255 es del usuario (bash, aquí, pierde la redirección).

## La pila de C

Las construcciones que anidan sin límite (funciones recursivas, `eval`, `.`, trampas, paréntesis en la aritmética y en `test`, patrones de extglob) miran cuánta pila de C queda antes de bajar un nivel, comparando la dirección actual con la de `main` y el límite de `RLIMIT_STACK`. Pasados tres cuartos, dan el error de bash y el shell sigue vivo. En bash, todas esas entradas acaban en `Segmentation fault`.

## Cómo se comprueba

- `make test_valgrind` pasa todas las baterías con valgrind (`--leak-check=full --show-leak-kinds=all --track-fds=yes --trace-children=yes`) y falla con cualquier error, cualquier bloque sin liberar (también los alcanzables) o cualquier descriptor abierto al salir.
- `make test_asan` las pasa con AddressSanitizer y UBSan.
- Los fuzzers (libFuzzer para el parser y las expansiones, AFL++ para el shell entero) buscan entradas que lo hagan caer.

42sh no enlaza `libtinfo` ni `ncurses`: lee él mismo la base de datos terminfo, porque esas bibliotecas dejan bloques alcanzables que valgrind ve.
