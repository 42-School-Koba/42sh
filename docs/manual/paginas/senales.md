# Trabajos y señales

## Grupos de procesos y terminal

En modo interactivo con control de trabajos (`set -m`), cada trabajo tiene su **grupo de procesos**: el primer proceso es el líder y su PID es el del grupo, y los demás procesos del pipeline se unen a él. El terminal tiene un grupo en **primer plano**, que es el que lee del teclado y recibe las señales de las teclas: ++ctrl+c++ manda `SIGINT`, ++ctrl+z++ `SIGTSTP` y ++ctrl+backslash++ `SIGQUIT`.

`jobcontrol.c` da el terminal al trabajo que pasa a primer plano (`tcsetpgrp`) y lo recupera cuando termina o se detiene, junto con el modo del terminal: si un programa como `vim` se detiene con el terminal en modo crudo, el shell vuelve a poner el suyo, y al traerlo con `fg` le devuelve el que tenía.

Tanto el padre como el hijo ponen al hijo en su grupo (`setpgid` en los dos lados), para que no haya una carrera entre el `fork` y el primer `tcsetpgrp`.

## El shell y las señales

| Señal | Qué hace el shell interactivo |
| --- | --- |
| `SIGINT` | Corta la línea que se está editando; mientras espera a un trabajo, lo deja morir y sigue |
| `SIGQUIT`, `SIGTERM` | Las ignora |
| `SIGTSTP`, `SIGTTIN`, `SIGTTOU` | Las ignora (con control de trabajos) |
| `SIGCHLD` | Apunta que hay hijos que recoger |
| `SIGWINCH` | Vuelve a pintar la línea con el ancho nuevo |
| `SIGHUP` | Manda `SIGHUP` a sus trabajos y sale |

Los hijos empiezan con las señales por defecto, salvo las que el usuario ignora con `trap '' SEÑAL`. Los trabajos en segundo plano sin control de trabajos ignoran `SIGINT` y `SIGQUIT`, como en bash.

Los manejadores solo apuntan que la señal ha llegado; el trabajo de verdad se hace en `executor_checkpoint`, entre orden y orden, y en las esperas. Así ninguna función que no es segura en un manejador se llama desde él. Además, cada manejador deja un byte en una tubería interna, y el editor espera a la vez al teclado y a esa tubería: una señal que llega justo antes de que empiece a esperar lo despierta igual, sin bloquear señales con la máscara de `pselect` (con la que valgrind 3.22 da a veces un falso error).

## Trampas

`trap` (`src/internal/trap.c`) guarda una orden por señal. Cuando la señal llega, se ejecuta en el siguiente punto seguro: entre órdenes, o al volver de una espera. `EXIT` se ejecuta al salir, `ERR` tras una orden que falla, `DEBUG` antes de cada orden y `RETURN` al volver de una función o de un `.`. Una trampa que se dispara dentro de sí misma pasa por la guarda de pila de las funciones.

Una señal que ya llegaba ignorada al arrancar el shell no se puede atrapar ni restaurar: `trap` lo acepta sin hacer nada, y `trap` o `trap -p` la muestran como `trap -- '' SEÑAL`. Así es en el shell no interactivo, como pide POSIX; en el interactivo, como en bash, solo con `SIGINT`, `SIGQUIT` y `SIGTERM`, y las demás vuelven a su acción por defecto y se pueden atrapar. Los hijos reciben la disposición original de la señal, salvo que haya una trampa con orden (la acción por defecto) o que la ignore; `SIGTSTP`, `SIGTTIN` y `SIGTTOU`, la acción por defecto salvo que queden fijas, como en bash.

En un subshell, y en `$(trap)`, `trap` muestra las trampas del padre hasta que el subshell cambie alguna, aunque allí ya no estén puestas: así `guardado=$(trap)` guarda las trampas para restaurarlas después con `eval "$guardado"`. Un proceso en primer plano que muere por una señal que el shell tiene atrapada da solo la descripción (`User defined signal 1`), y uno en segundo plano no da aviso, como en bash.

```consola
$ 42sh -c 'trap "echo recibida USR1" USR1; kill -USR1 $$; echo sigue'
recibida USR1
sigue
$ 42sh -c 'trap "" INT; trap -p'
trap -- '' SIGINT
```

## Avisos de muerte

Un proceso que muere por una señal da el mensaje de bash (`Segmentation fault`, `Killed`, `Aborted`...), con `(core dumped)` si dejó un core. En un trabajo en segundo plano, el aviso lleva su número y su texto, como `[1]+  Killed  sleep 100`.

`saved.c` recuerda el estado de los procesos ya olvidados de la tabla, en un búfer circular de hasta `CHILD_MAX` (32768) entradas, para que `wait PID` dé su código aunque haya terminado hace tiempo.

## Pruebas

`tests/jobs/` abre 42sh en un pseudo-terminal con un emulador (pyte), le manda ++ctrl+z++, `fg`, `bg`, ++ctrl+c++... y comprueba los mensajes de bash, que el shell sigue respondiendo y que no queda ningún proceso vivo.
