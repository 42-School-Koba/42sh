# Ejecución

El ejecutor (`src/executor/`) recorre el árbol. `execute` reparte por tipo de nodo: listas, `&&`, `||`, `!`, pipelines, órdenes simples, grupos, subshells, compuestos, definiciones de funciones, `coproc`, `(( ))`, `for (( ))` y `[[ ]]`.

## Una orden simple

`simple.c` hace, en orden:

1. Expande las palabras y las asignaciones.
2. Si no queda ninguna palabra, aplica las asignaciones al shell y las redirecciones (para abrir o crear ficheros) y termina.
3. Busca el nombre: función, builtin o programa (`search.c`, con el `PATH` y la tabla hash).
4. **Función o builtin**: aplica las redirecciones en el propio shell, apuntadas en una lista para deshacerlas al acabar, y las asignaciones de delante como temporales.
5. **Programa**: crea un hijo, que aplica las redirecciones y las asignaciones y llama a `execve`. El padre espera.

`execute_in_child` es lo que hace un hijo que va a terminar (un subshell, un elemento de un pipeline): la última orden se ejecuta con `execve` directamente, sin otro `fork`.

## Procesos y trabajos

Todo hijo que se espera es un **trabajo** de la tabla (`jobs.c`) y sale de `job_spawn`, también los de las sustituciones (trabajos internos, que `jobs` no lista). `process.c` crea los procesos y espera, y da los avisos de una muerte por señal como bash. Un `fork` que falla se reintenta como en bash (1, 2, 4 y 8 segundos); si sigue fallando, la orden se corta.

`pipeline.c` crea los pipelines: un hijo por elemento, conectados con tuberías, todos en el mismo grupo de procesos. Con `lastpipe`, el último corre en el shell.

## Compuestos y funciones

`compound.c` ejecuta los `if`, los bucles, `case`, `select`, `(( ))` y `for (( ))`. `break`, `continue` y `return` no usan saltos: ponen una marca (`shell.breaking`, `shell.continuing`, `shell.returning`) que para `execute` hasta el bucle, la función o el `.` que la consume.

`function.c` guarda las funciones (una copia del cuerpo), las llama con su entorno de variables locales y lleva la pila de llamadas (`FUNCNAME`, el prefijo de los errores). Antes de cada llamada, `eval` o `.`, mira cuánta pila de C queda: si no hay margen, da el error de bash y sigue vivo.

## Redirecciones

`redirect.c` abre los ficheros y mueve los descriptores. En un hijo, se aplican sin más. En el shell (builtins, compuestos, la orden sin nombre), cada descriptor que se pisa se guarda antes en otro, a partir del 10, para restaurarlo al acabar. Esos descriptores, y el del script (en el 255), están en un registro (`inc/internal/descriptor.h`): si el usuario redirige justo a uno de esos números, el del shell se aparta a otro y el número queda para el usuario.

## Entre orden y orden

`executor_checkpoint` se ejecuta tras cada orden: recoge los hijos que han terminado, avisa de los trabajos y ejecuta las trampas de las señales que hayan llegado.

## Pruebas

`tests/shell/` tiene más de 800 casos que se ejecutan en 42sh y en bash y se comparan: la salida, los errores y el código de salida. El ejecutor entero se prueba con AFL++ en una caja de arena (sin `execve`, con un límite de procesos y en su propio espacio de usuarios y montajes).
