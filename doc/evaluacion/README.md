# Ensayo de la evaluación a mano

Lo que la hoja de evaluación (`doc/Evaluación.md`) pide y los tests automáticos no pueden comprobar del todo: lo que necesita un terminal real, programas interactivos (emacs, vim) o teclas. Todo lo demás ya lo prueban `make test`, `make test_editor` y `make test_jobs`.

Cada bloque se copia y se pega en 42sh tal cual. Lo que va después de `#` dice qué hay que ver.

## 0. Preparación

```bash
make
doc/evaluacion/lanzar.sh                   # 42sh con el valgrind de la hoja y .valgrind.supp
HOJA=1 doc/evaluacion/lanzar.sh            # el comando de la hoja tal cual, sin supresiones
SIN_VALGRIND=1 doc/evaluacion/lanzar.sh    # sin valgrind: para emacs y vim, que bajo valgrind van muy lentos
```

`lanzar.sh` usa `HOME=/tmp/42sh-evaluacion`, que se conserva entre sesiones (para probar que el historial sobrevive a un reinicio), y empieza en `$HOME/trabajo`, donde las pruebas crean sus ficheros. Dentro de 42sh, `$EVAL` es esta carpeta.

**Cómo leer valgrind.** Con `--trace-children=yes` valgrind vigila también los programas que lanza 42sh (`ls`, `sort`, `emacs`...) y avisa de sus fugas, que no son nuestras. `lanzar.sh` las suprime con `.valgrind.supp` (todo lo de `/usr/bin` y `/usr/sbin`, y termcap), como el script `leaks` de la raíz, así que cualquier fuga que salga es de 42sh. Los descriptores abiertos no se pueden suprimir: al salir con `exit`, 42sh no debe tener más que 0, 1 y 2, y un descriptor del 3 al 9 heredado por un programa es el que pidió el usuario (`cat <&4`), que bash pasa igual. Los evaluadores lanzan el comando sin supresiones (`HOJA=1`): conviene saber explicarles que esas fugas son de `ls` o `sort`, no del shell.

**Pendiente antes de la evaluación:** la hoja cambia de modo con `set -o readline`, que hoy da `invalid option name` (bash tampoco lo tiene). Está en `plan.md`. Hasta que esté, la sección del editor se prueba con `set -o emacs`.

## 1. Control de trabajos

Si algo falla, falla la sección entera. Mejor sin valgrind (emacs).

Hace falta emacs en modo texto: `sudo apt install emacs-nox` (en las máquinas de 42 ya está).

```bash
rm -f fifo; mkfifo fifo
ls -lR /usr >fifo 2>&1 &
jobs                       # [1]+  Running   ls -lR /usr > fifo 2>&1 &
```

Las órdenes de los emacs, **una a una y con Enter**, como hará el evaluador. Pegadas de golpe, emacs no llega a detenerse antes del `jobs` y la pantalla se queda vacía hasta la siguiente orden; bash hace lo mismo.

```bash
emacs -nw &
```

(cinco veces, y después)

```bash
jobs                       # cinco emacs Stopped, el último con + y el penúltimo con -, y el ls Running
```

Traer cada emacs con `fg`, comprobar que funciona (escribir algo) y salir con `Ctrl+X Ctrl+C`. Repetir con cada número que dé `jobs`:

```bash
fg %2
```

```bash
jobs                       # solo queda el ls
cat <&4 fifo | cat -e      # como bash: "4: Bad file descriptor", porque el 4 no está abierto
cat fifo | cat -e          # la salida del ls con $ al final; cortar con Ctrl+C sin esperar
jobs                       # el ls acaba (Done o Broken pipe) y ya no queda nada
```

```bash
ls -Rl / 2>&1              # pulsar Ctrl+Z mientras sale: [1]+  Stopped  ls -Rl / 2>&1
jobs                       # el ls detenido
ps a | grep "ls -Rl /" | grep -v grep
kill PID                   # con el PID de la línea anterior (o: kill %1)
jobs                       # Terminated
jobs                       # ya nada
ps a | grep "ls -Rl /" | grep -v grep   # nada
```

`bg` (prueba sugerida):

```bash
sleep 30                   # Ctrl+Z
bg                         # [1]+ sleep 30 &
jobs                       # Running
kill %1; jobs
```

Salir con trabajos detenidos:

```bash
sleep 30                   # Ctrl+Z
exit                       # There are stopped jobs.
exit                       # ahora sí sale (y los mata)
```

## 2. Señales

```bash
. $EVAL/senales.sh         # un hijo muere con cada señal: aviso como bash, código 128+n; la última, SIGINT, corta el fichero (como bash) y vuelve el prompt
```

Las que detienen en vez de matar, una a una (cada una deja un trabajo detenido):

```bash
sh -c 'kill -s TSTP $$'    # [1]+  Stopped
sh -c 'kill -s STOP $$'    # [2]+  Stopped
jobs
kill -9 %1 %2; jobs
```

Teclas:

- Prompt vacío, pulsar `Ctrl+C`: vuelve a salir un prompt vacío.
- `cat`, Enter, y `Ctrl+\`: `Quit (core dumped)` y el prompt.
- `cat`, Enter, y `Ctrl+C`: el prompt, sin mensaje.
- `sleep 100`, Enter, y `Ctrl+C`: el prompt; `echo $?` da 130.

## 3. El pipe de la hoja

```bash
base64 < /dev/urandom | head -c 1000 | grep 42 | wc -l | sed -e s/1/Yes/g -e s/0/No/g
ps a | grep 'base64' | grep -v 'grep'      # nada: no queda ningún base64 colgado
```

## 4. Historial

```bash
echo uno
echo dos
echo tres
fc -l                      # el historial numerado
```

```bash
!-3                        # muestra y ejecuta "echo dos" (!-1 es el fc -l, !-2 el echo tres)
```

Con un número de `fc -l`:

```bash
!N                         # cambiar N por el número de "echo uno"
```

Persistencia: salir con `exit`, volver a lanzar `doc/evaluacion/lanzar.sh` y pulsar flecha arriba (o `fc -l`): siguen las órdenes de antes.

Editor (mejor sin valgrind):

```bash
fc -e vim -1 -10           # las 10 últimas órdenes en vim, de la más nueva a la más vieja
```

Dejar en vim solo un par de líneas (por ejemplo `echo editado`), guardar con `:wq`: 42sh las muestra y las ejecuta, y entran en el historial en lugar de `fc`.

Búsqueda: `Ctrl+R`, escribir `dos`: aparece `echo dos`; Enter lo ejecuta. `Ctrl+R` otra vez busca la anterior; `Ctrl+G` cancela.

## 5. Completado

Pulsar `Tab` donde pone `<Tab>`:

```text
ls /sbin/<Tab><Tab>        # solo lo que hay en /sbin
mkdi<Tab>                  # mkdir (del PATH)
unali<Tab>                 # unalias (builtin)
```

```bash
abc=def
```

```text
echo ${a<Tab>              # echo ${abc}
```

```bash
unset abc
```

```text
echo ${a<Tab>              # ya no ofrece abc
```

Bonus, autocompletado de parámetros:

```bash
_ramas() { COMPREPLY=($(compgen -W "main desarrollo pruebas" -- "$2")); }
complete -F _ramas cambia
```

```text
cambia d<Tab>              # cambia desarrollo
cambia <Tab><Tab>          # lista las tres
cd <Tab><Tab>              # sin especificación: solo directorios
```

## 6. Modos de edición

```bash
set -o vi
set -o emacs               # (set -o readline cuando esté hecho)
set -o | grep -E '^(vi|emacs)'
```

Atajos del enunciado. Para cada uno, escribir `echo uno dos tres` (sin Enter) y probar.

**Readline** (`set -o emacs`):

| Tecla | Qué hace |
| --- | --- |
| `Ctrl+B` / `Ctrl+F` | un carácter atrás / adelante |
| `Ctrl+P` / `Ctrl+N` | orden anterior / siguiente del historial |
| `Ctrl+_` | deshacer |
| `Ctrl+T` | intercambia los dos caracteres del cursor |
| `Alt+T` | intercambia las dos palabras del cursor |

**Vi** (`set -o vi`; `Esc` pasa a modo comando):

| Tecla | Qué hace |
| --- | --- |
| `h` `l` | carácter a la izquierda / derecha |
| `j` `k` | orden siguiente / anterior del historial |
| `w` `W` `e` `E` `b` `B` | por palabras (minúscula: palabra; mayúscula: hasta el blanco) |
| `0` `^` `$` | principio, primer no blanco, final |
| `3\|` | a la columna 3 |
| `f` `F` + letra | a la siguiente / anterior aparición de la letra |
| `;` `,` | repite la última `f`/`F`, en el mismo sentido / al revés |
| `i` `I` `a` `A` | insertar: antes del cursor, al principio, después, al final |
| `r` + letra / `R` | sustituye un carácter / modo sustitución hasta `Esc` |
| `cw` `C` `S` | cambia palabra / hasta el final / la línea entera |
| `x` `X` | borra el carácter del cursor / el de antes |
| `dw` `dd` `D` | borra palabra / línea / hasta el final |
| `yw` `yy` `Y` + `p` `P` | copia y pega después / antes |
| `u` `U` | deshace el último cambio / todos los de la línea |
| `#` | comenta la línea, la ejecuta (no hace nada) y queda en el historial |
| `v` | abre la línea en `$VISUAL`/`$EDITOR` (vi); al guardar, se ejecuta |

## 7. Bonus

```bash
$EVAL/script.sh            # (con "." delante también vale, pero la trampa EXIT sale al cerrar 42sh) while, for, if, case, funciones, recursión, heredocs, arrays...
```

Fuera de 42sh, la salida tiene que ser idéntica a la de bash:

```bash
diff <(bash doc/evaluacion/script.sh) <(./42sh doc/evaluacion/script.sh) && echo IGUAL
```

## 8. Lo que no tenemos

Las partes opcionales se corrigen con ficheros que la hoja adjunta en la intranet (`42sh.quoting.txt`, `42sh.pattern_matching.txt`, `42sh.expansions.txt`, `42sh.grouped_commands.txt`, `42sh.command_sub.txt`, `42sh.exp_arithm.txt`, `42sh.process_sub.txt`, `42sh.history.txt`, `42sh.alias.txt`, `42sh.hash.txt` y `42sh.test.txt`). No están en el repositorio: si se consiguen, se pasan todos de una vez. Los mismos temas están cubiertos por `tests/shell/casos/`, comparando con bash.
