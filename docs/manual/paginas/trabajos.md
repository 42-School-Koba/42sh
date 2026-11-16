# Trabajos

Un **trabajo** es una orden que el shell lanza y vigila: un programa, un pipeline entero o un subshell. En modo interactivo, cada trabajo tiene su grupo de procesos, y solo el que está en primer plano lee del terminal y recibe las teclas ++ctrl+c++ y ++ctrl+z++.

## Primer y segundo plano

Una orden con `&` al final se ejecuta en segundo plano: el shell da su número y su PID y vuelve al prompt sin esperar.

```text
42sh> sleep 100 &
[1] 4242
42sh> vim notas.txt              ← Ctrl+Z
[2]+  Stopped                 vim notas.txt
42sh> jobs
[1]-  Running                 sleep 100 &
[2]+  Stopped                 vim notas.txt
42sh> fg
vim notas.txt
```

| Orden o tecla | Qué hace |
| --- | --- |
| ++ctrl+z++ | Detiene el trabajo en primer plano |
| ++ctrl+c++ | Termina el trabajo en primer plano |
| `jobs` | Lista los trabajos (`-l` con los PID, `-p` solo los PID, `-r` y `-s` los que corren o están detenidos) |
| `fg [%n]` | Trae un trabajo al primer plano |
| `bg [%n]` | Sigue con un trabajo detenido, en segundo plano |
| `%n`, `%n &` | Lo mismo que `fg %n` y `bg %n` |
| `wait [%n]` | Espera a que termine un trabajo, o todos |
| `kill %n` | Manda una señal (por defecto `TERM`) a todos los procesos del trabajo |
| `disown [%n]` | Olvida el trabajo: el shell ya no lo vigila ni lo termina al salir |
| `suspend` | Detiene el propio shell |

En `jobs`, `+` marca el trabajo **actual** (el último que se detuvo o se lanzó) y `-` el **anterior**. Son los que usan `fg` y `bg` sin argumentos.

## Cómo nombrar un trabajo

| Forma | Qué trabajo |
| --- | --- |
| `%1` | El número 1 |
| `%+` o `%%` | El actual |
| `%-` | El anterior |
| `%vim` | El que empieza por `vim` |
| `%?notas` | El que contiene `notas` |

## Avisos

Cuando un trabajo en segundo plano termina o se detiene, el shell avisa antes del siguiente prompt, con el formato de bash. Con `set -b` (`set -o notify`) avisa en el momento, sin estropear la línea que se está escribiendo. Un programa que muere por una señal da el mensaje de bash, como `Segmentation fault (core dumped)`.

```consola-aprox
$ sleep 0.2 & wait; echo "terminó con $?"
[1] 4242
terminó con 0
$ 42sh -c 'kill -TERM $$'
Terminated
```

Al salir con trabajos detenidos, el shell avisa la primera vez (`There are stopped jobs.`) y sale a la segunda; con `shopt -s checkjobs` avisa también de los que siguen corriendo. Con `shopt -s huponexit`, un shell de login manda `SIGHUP` a todos sus trabajos al salir.

## Fuera del modo interactivo

En un script no hay control de trabajos (`set -m` lo activa): los trabajos en segundo plano no tienen grupo propio y no se avisa de que terminan, pero `&`, `wait`, `$!` y `jobs` funcionan igual.

```consola
$ 42sh -c 'sleep 0.1 & echo "PID en \$!: ${!:+sí}"; wait $!; echo "estado: $?"'
PID en $!: sí
estado: 0
```

La variable `auto_resume` permite traer un trabajo detenido escribiendo su nombre, como en bash: con `exact`, el nombre entero; con `substring`, una parte; con cualquier otro valor, el principio.
