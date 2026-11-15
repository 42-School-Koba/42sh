# Ensayo de la evaluación a mano

Ensayo de la defensa, con las secciones de `hoja-basica.md` (original en `hoja-basica.pdf`) en su orden. La hoja con la que se evaluará el proyecto no se puede ver hasta entregarlo, así que esta y `hoja-modular.md` son hojas antiguas que sirven de muestra de lo que suele probar un evaluador, no de requisitos: lo que obliga es el enunciado 5.0, y lo que una hoja pide y el enunciado no (un fichero `author`, `setenv`, `set -o readline`) no se hace. Aquí está lo que hay que ver con cada prueba y lo que conviene saber explicar. Las pruebas que no son de la hoja van marcadas como **extra**: son las que un evaluador suele añadir en las secciones abiertas ("all their features", "with all its features").

Las pruebas obligatorias que se pueden comparar con bash ya dan lo mismo en 42sh, y `make test`, `make test_editor` y `make test_jobs` cubren el resto. Este ensayo es para lo que solo se ve en un terminal real: teclas, programas interactivos y valgrind.

Cada bloque se copia y se pega en 42sh tal cual. Lo que va después de `#` dice qué hay que ver. Las órdenes que esperan texto o teclas se escriben a mano.

**La otra hoja.** `hoja-modular.md` (original en `hoja-modular.pdf`, de 2020) es más exigente: da la salida exacta de cada orden y tiene módulos parecidos a los del enunciado 5.0. Lo que se puede comparar con bash está en los tests: `tests/shell/casos/basicos.txt`, `redirecciones.txt`, `builtins.txt` y `modulos.txt` (alias, hash, test), y la sintaxis en `tests/parser/casos/evaluacion.txt`. Lo interactivo coincide con lo que se ensaya aquí: trabajos con `emacs -nw` y `mkfifo`, señales (`senales.sh`), historial con `fc` y `Ctrl+R`, autocompletado con `${a` y los atajos de vi y emacs. Está escrita para macOS: `cd -L /tmp; cd -P ..` da `/private` (en Linux, `/`), `/sbin/yubikey_shell` no existe (sirve cualquier fichero sin permiso de ejecución, como `/etc/hosts`), `leaks` es valgrind y los mensajes de `ls` llevan otro formato.

## 0. Preparación

```bash
make
docs/evaluacion/lanzar.sh                       # 42sh bajo valgrind, con programas.supp
SIN_SUPRESIONES=1 docs/evaluacion/lanzar.sh     # el mismo valgrind, sin supresiones
SIN_VALGRIND=1 docs/evaluacion/lanzar.sh        # sin valgrind: para emacs y vim, que bajo valgrind van muy lentos
```

`lanzar.sh` usa `HOME=/tmp/42sh-evaluacion`, que se conserva entre sesiones para probar que el historial sobrevive a un reinicio. Empieza en `$HOME/trabajo`, donde las pruebas crean sus ficheros. Dentro de 42sh, `$EVAL` es esta carpeta.

**Memoria.** La hoja solo pide vigilar la memoria con `top`: con `top -p $$` en otro terminal, la memoria de 42sh no tiene que crecer de una orden a otra. Lo habitual es que el evaluador use valgrind, y `lanzar.sh` lo lanza con las opciones más duras, `--leak-check=full --show-leak-kinds=all --track-fds=yes --trace-children=yes`.

**Cómo leer valgrind.**
- Con `--trace-children=yes` valgrind vigila también los programas que lanza 42sh (`ls`, `sort`, `emacs`...) y avisa de sus fugas, que no son nuestras. `lanzar.sh` las suprime con `programas.supp` (todo lo de `/usr/bin`, `/usr/sbin`, `/bin` y `/sbin`: con `PATH=/bin:/usr/bin`, como en la hoja, valgrind los nombra `/bin/ls`), como el script `leaks` de la raíz, así que cualquier fuga que salga es de 42sh.
- Con valgrind 3.18 (el de Ubuntu 22.04) y un clang 14 o posterior, la información de depuración tiene que ser DWARF 4: el Makefile compila con `-gdwarf-4`. Con el DWARF 5 que clang usa por defecto, ese valgrind abandona al arrancar con `Possibly corrupted debuginfo file`. Probado en un Ubuntu 22.04 (clang 14, glibc 2.35, valgrind 3.18.1): compila sin avisos y las baterías salen limpias.
- Valgrind 3.21 añadió comprobaciones de `aligned_alloc` y de `realloc` con tamaño 0, que hacen saltar a `cat` (`Invalid size value: 131073 alignment value: 4096`). También las suprime `programas.supp`; un valgrind anterior no conoce esos tipos y no arranca con ese fichero, así que con él hay que quitar esas entradas. Sin supresiones, el evaluador las verá con cualquier `cat` de un pipe: son de `cat`.
- Bajo valgrind, los mensajes de los programas empiezan por su ruta (`/usr/bin/ls: cannot access...`): valgrind les cambia `argv[0]` por la ruta completa al seguirlos. Con bash pasa igual, y sin valgrind sale `ls:`.
- Los descriptores abiertos no se pueden suprimir. Al salir de un programa, valgrind lista los que ese programa no cerró. Si las pilas son de `/usr/bin/emacs-nox` u otro programa, son suyos. `base64 /dev/urandom` deja abierto `/dev/urandom` porque muere por SIGPIPE cuando `head` ya tiene sus 1000 bytes.
- Un descriptor que 42sh dejara pasar a un hijo aparecería como `<inherited from parent>`. Del 3 al 9 solo puede ser uno que pidió el usuario (`cat 4<fichero`), que bash pasa igual. Al salir con `exit`, 42sh no debe tener más que 0, 1 y 2.
- El evaluador lanzará valgrind sin supresiones: conviene saber explicarle que esas fugas y descriptores son de `ls` o `emacs`, no del shell.

## Parte obligatoria

### Author file

No aplica: es de la versión antigua del proyecto y el enunciado 5.0 no lo pide, igual que `setenv` y `unsetenv`.

### Fork and execve

```bash
foo                        # 42sh: foo: command not found, y el prompt
/bin/ls
/bin/ls -laF
/bin/ls -l -a -F
```

### Builtins

```bash
exit                       # vuelve a la shell de antes; lanzar 42sh otra vez
echo "It works"
echo It works
cd /tmp; /bin/pwd          # /tmp
cd /; cd tmp; /bin/pwd     # /tmp (ruta relativa)
cd; /bin/pwd               # $HOME
cd -; /bin/pwd             # cd - escribe /tmp; pwd, /tmp
mkdir -p ~/dir; cd ~/dir; /bin/pwd
cd ~/trabajo
```

### Environment management

`setenv` y `unsetenv` no existen. El enunciado 5.0 lo dice expresamente: *"env is a binary and not a shell built-in. Built-ins setenv and unsetenv are exclusive to the CSH shell family"*. La hoja admite la sintaxis de cada shell (*"depending on the implemented syntax"*), y la nuestra es la de POSIX:

```bash
env                        # clave=valor
export FOO=bar; env | grep FOO
echo $FOO                  # bar
/usr/bin/env | grep FOO    # FOO=bar
unset FOO; env | grep FOO  # nada
unset FOO; env | grep FOO  # nada, y unset no da error
/usr/bin/env | grep FOO    # nada
```

### PATH management

```bash
unset PATH; export PATH=/bin:/usr/bin
ls                         # funciona
emacs                      # se abre; salir con Ctrl+X Ctrl+C
unset PATH
ls                         # 42sh: ls: No such file or directory (bash da lo mismo)
emacs                      # también falla
/bin/ls                    # funciona
/usr/bin/emacs             # se abre
export PATH=/usr/local/bin:/usr/bin:/bin
```

Hace falta emacs en modo texto: `sudo apt install emacs-nox`. Si `emacs` abre una ventana, usar `emacs -nw`.

### Command line management

Enter con la línea vacía, con un espacio y con espacios y tabuladores: no pasa nada y vuelve el prompt.

`Tab` completa, como en bash. Para escribir un tabulador de verdad se pulsa `Ctrl+V` y después `Tab`, como en bash (en emacs y en el modo inserción de vi). También se puede pegar una línea con tabuladores: lo pegado entra tal cual. Este bloque tiene tabuladores reales:

```text
	 	 /bin/ls	 -l 	 -A	 
```

### Pipes

```bash
ls | cat -e
ls | sort | cat -e
base64 /dev/urandom | head -c 1000 | grep 42 | wc -l | sed -e 's/1/Yes/g' -e 's/0/No/g'
ps a | grep base64 | grep -v grep      # nada: no queda ningún base64 colgado
```

### Simple redirections

```bash
echo "Testing redirections," > /tmp/test.txt
echo "with multiple lines" >> /tmp/test.txt
cat /tmp/test.txt          # las dos líneas
wc -c < /tmp/test.txt      # 42
```

### Logical operators

```bash
ls -l && ls                # las dos
ls something || ls         # el error y después ls
ls || ls something         # solo el primero
```

### Several commands following each other

La hoja escribe `touch` a secas. Le falta el nombre: así, `touch` da `missing file operand`.

```bash
ls -1; touch newfile; ls -1        # la segunda lista tiene newfile de más
```

### A lil bit of everything

Hay que lanzarlo en una carpeta sin `test`:

```bash
cd /tmp; rm -rf test
mkdir test ; cd test ; ls -a ; ls | cat | wc -c > fifi ; cat fifi
cd ~/trabajo
```

La salida es `.  ..` y `5`. El 5 es `fifi` más el salto de línea: `wc` crea `fifi` antes de que `ls` mire la carpeta. Es una carrera entre los procesos del pipe, igual que en bash. En la práctica la gana `wc`: 30 de 30 intentos dieron 5, en 42sh y en bash.

## Parte opcional

### Inhibitors

Escribir a mano, línea a línea. Aquí no hay comentarios: dentro de unas comillas abiertas, un `#` es texto y saldría en el `echo`.

```text
echo "
hola mundo"
echo '
hola mundo'
ls \
-la
```

Tras cada línea con la comilla abierta o el `\` final sale el prompt de continuación (`> `). Los dos `echo` escriben una línea vacía y `hola mundo` (el salto de línea de dentro de las comillas también es texto), y el `ls` se ejecuta como `ls -la`.

**Extra:** `echo "a\"b" 'c\d' e\ f` da `a"b c\d e f`.

### Heredoc

Escribir a mano el poema después de la orden:

```bash
cd /tmp; sort << EOF | cat -e > sorted_poem ; sed -e 's/Roses/Turnips/' < sorted_poem > better_poem; cd -; echo "I prefer turnips anyway" >> /tmp/better_poem; cat /tmp/better_poem
```

```text
Roses are red
Violets are blue
All my base are belong to you
I love you
EOF
```

Sale el `cd -` (`/home/.../trabajo`) y después el poema ordenado, con `$`, `Turnips` y la última línea sin `$`. La hoja dice *bases* en la salida y *base* en el poema: sale lo que se escriba.

### File descriptor aggregation

```bash
rm -f nosuchfile
rm nosuchfile 2>&-                       # nada
rm nosuchfile 2>&1 | cat -e              # rm: cannot remove 'nosuchfile': No such file or directory$
echo "No dollar character" 1>&2 | cat -e # No dollar character (sin $)
```

El mensaje de la hoja (`rm: nosuchfile: No such file or directory$`) es el del `rm` de macOS. Lo escribe `rm`, no el shell.

**Extra** (el enunciado pide `>&` y `<&`, y el ejemplo de precedencia):

```bash
ls doesnotexist . 2>&1 >/dev/null       # el error sale
ls doesnotexist . >/dev/null 2>&1       # nada
exec 3>/tmp/fd3; echo hola >&3; exec 3>&-; cat /tmp/fd3
cat <&3                                  # 42sh: 3: Bad file descriptor
```

### Line edition

En modo emacs, el de por defecto:

| Prueba de la hoja | Teclas |
| --- | --- |
| Mover el cursor | `←` `→` |
| Editar donde está el cursor | escribir o borrar en medio de la línea |
| Principio y final | `Inicio` `Fin` (también `Ctrl+A` y `Ctrl+E`) |
| Historial | `↑` `↓` |
| Palabra a palabra | `Ctrl+←` `Ctrl+→` |
| Copiar y pegar | cortar con `Ctrl+K` `Ctrl+U` `Ctrl+W` `Alt+D` `Alt+Backspace` y pegar con `Ctrl+Y` (`Alt+Y` recorre lo anterior); copiar sin borrar con `Alt+W`: sin marca copia la línea entera, y con `Ctrl+Espacio` se pone la marca y copia de ahí al cursor. En modo vi, `yw`/`yy`/`Y` y `p`/`P` |
| Varias líneas | una línea más larga que el terminal se edita entera (`Ctrl+A` sube a su principio); una orden con comillas o `\` abiertas sigue en la línea siguiente |

`Inicio` y `Fin` funcionan con todas las secuencias que mandan los terminales: `ESC[H`/`ESC[F` (VS Code, GNOME Terminal, iTerm2), `ESC O H`/`ESC O F` (teclado en modo aplicación), `ESC[1~`/`ESC[4~` (tmux, screen, consola de Linux), `ESC[7~`/`ESC[8~` (rxvt) y las del terminfo del terminal, en emacs y en vi.

**Extra:** los atajos que pide el enunciado 5.0.

```bash
set -o vi
set -o emacs
set -o | grep -E '^(vi|emacs)'
```

Para cada atajo, escribir `echo uno dos tres` (sin Enter) y probar.

**Emacs** (`set -o emacs`):

| Tecla | Qué hace |
| --- | --- |
| `Ctrl+B` / `Ctrl+F` | un carácter atrás / adelante |
| `Ctrl+P` / `Ctrl+N` | orden anterior / siguiente del historial |
| `Ctrl+_` | deshacer |
| `Ctrl+T` | intercambia los dos caracteres del cursor |
| `Alt+T` | intercambia las dos palabras del cursor |
| `Alt+F` / `Alt+B` | una palabra adelante / atrás |
| `Ctrl+K` / `Ctrl+U` | corta hasta el final / desde el principio |
| `Ctrl+W` / `Alt+Backspace` / `Alt+D` | corta la palabra de detrás (hasta el espacio / hasta la puntuación) / la de delante |
| `Ctrl+Y` / `Alt+Y` | pega lo último cortado / justo después, lo cambia por lo anterior |
| `Ctrl+Espacio`, `Alt+W` | pone la marca, copia de la marca al cursor (sin marca, la línea) |
| `Ctrl+X Ctrl+X` | cambia el cursor y la marca |
| `Ctrl+V` | inserta la tecla siguiente tal cual (`Ctrl+V Tab` da un tabulador) |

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

### Back quotes

```bash
echo `ls -l`               # la salida de ls -l en una línea, no el texto "ls -l"
```

**Extra:** ``echo `echo \`echo dentro\``` da `dentro`, y `echo $(echo $(echo dentro))` también.

### Globing

En el código no hay `glob(3)` ni `fnmatch(3)`: el motor es `src/expansion/pattern.c` y las rutas, `src/expansion/glob.c`.

```bash
cd /tmp; rm -rf g; mkdir g; cd g; touch a1 a2 b1 bb .oculto
echo *                     # a1 a2 b1 bb (sin .oculto)
echo a?                    # a1 a2
echo [ab]1                 # a1 b1
echo [!a]*                 # b1 bb
echo [a-b][0-9]            # a1 a2 b1
echo {a,b}1 x{1..3}        # a1 b1 x1 x2 x3
echo .*                    # .oculto (sin . ni ..: globskipdots, activa por defecto como en bash 5.2)
echo z*                    # z* (sin coincidencias se queda tal cual)
echo "*" \*                # * *
cd ~/trabajo
```

### Sub-shell

```bash
(cd /; pwd); pwd           # / y después la carpeta de antes
(exit 3); echo $?          # 3
(echo uno; echo dos) | cat -e
x=fuera; (x=dentro; echo $x); echo $x      # dentro, fuera
(sleep 1; echo fin) &      # el aviso [1] PID, y fin al segundo
{ echo uno; echo dos; } > /tmp/grupo; cat /tmp/grupo
```

### Local variables

```bash
a=uno; echo $a             # uno
env | grep '^a='           # nada: no está exportada
set | grep '^a='           # a=uno
export a; env | grep '^a=' # a=uno
b=dos env | grep '^b='     # b=dos, solo para esa orden
echo $b                    # nada
unset a; echo $a; env | grep '^a='     # nada
echo ${?}                  # 1 (el grep que no encontró nada)
```

### History

```bash
echo uno
echo dos
echo tres
history                    # o fc -l: el historial numerado
!!                         # repite la anterior
!-3                        # la tercera empezando por el final
!N                         # cambiar N por el número de "echo uno"
!ec                        # la última que empieza por ec
history -c; history        # vacío
```

- Flechas `↑` `↓`: recorren el historial.
- Búsqueda: `Ctrl+R`, escribir `dos`: aparece `echo dos`; Enter la ejecuta. `Ctrl+R` otra vez busca la anterior y `Ctrl+G` cancela.
- Persistencia: salir con `exit`, volver a lanzar `docs/evaluacion/lanzar.sh` y pulsar `↑` (o `history`): siguen las órdenes de antes.
- **Extra:** `fc` (mejor sin valgrind). `fc -e vim -1 -10` abre las 10 últimas órdenes en vim. Dejar un par de líneas (por ejemplo `echo editado`) y guardar con `:wq`: 42sh las muestra, las ejecuta y las mete en el historial en lugar de `fc`.

### Files manipulation

Descriptores (ver también *File descriptor aggregation*):

```bash
exec 4>/tmp/fd4; echo cuatro >&4; exec 4>&-; cat /tmp/fd4
exec 5</tmp/fd4; read linea <&5; echo $linea; exec 5<&-
echo hola 1>/tmp/uno 2>/tmp/dos; cat /tmp/uno
cat < /tmp/uno > /tmp/copia; cat /tmp/copia
echo abc <>/tmp/rw; cat /tmp/rw
```

`read` con todas sus opciones (`help read`):

```bash
read a b; echo "[$a] [$b]"           # escribir "uno dos tres": [uno] [dos tres]
read -r l; echo "$l"                 # escribir a\b: a\b (sin -r, ab)
read -p "nombre> " n; echo $n
read -s -p "clave> " c; echo; echo $c        # no se ve lo que se escribe
read -n 3 t; echo; echo $t           # vuelve sola tras 3 caracteres
read -t 2 t; echo $?                 # sin escribir nada: 142 a los 2 s
read -d , d <<< "uno,dos"; echo $d   # uno
read -a arr <<< "x y z"; echo ${arr[1]}      # y
IFS=: read u v <<< "1:2"; echo $u-$v         # 1-2
read -u 5 q 5<<< cinco; echo $q      # cinco
read -e -i inicial e; echo $e        # edita "inicial" con el editor
read; echo $REPLY
```

### Autocompletado (la hoja lo llama "Files manipulation" otra vez)

Pulsar `Tab` donde pone `<Tab>`:

```text
mkdi<Tab>                  # mkdir (del PATH)
unali<Tab>                 # unalias (builtin)
ls /us<Tab>                # ls /usr/
ls /sbin/<Tab><Tab>        # solo lo que hay en /sbin
cd ~/tra<Tab>              # cd ~/trabajo/
```

```bash
abc=def
```

```text
echo ${a<Tab>              # echo ${abc}
echo $HO<Tab>              # echo $HOME
```

**Extra**, completado programable:

```bash
_ramas() { COMPREPLY=($(compgen -W "main desarrollo pruebas" -- "$2")); }
complete -F _ramas cambia
```

```text
cambia d<Tab>              # cambia desarrollo
cambia <Tab><Tab>          # lista las tres
cd <Tab><Tab>              # solo directorios
```

### Job control

Mejor sin valgrind: con emacs bajo valgrind todo va muy lento.

**`Ctrl+Z` no funciona con `valgrind --trace-children=yes`**, ni en 42sh ni en bash. Valgrind recibe el SIGTSTP de un programa que vigila y no lo detiene. Sin `--trace-children`, o sin valgrind, funciona. Si el evaluador lo prueba con valgrind, se puede enseñar que bash hace lo mismo (`valgrind --trace-children=yes bash`, `sleep 30` y `Ctrl+Z`). Un `kill -STOP PID` desde otro terminal sí detiene el programa también con valgrind, y 42sh da el aviso `Stopped`. Por lo mismo, bajo valgrind `emacs -nw &` sale `Running` en vez de `Stopped`: valgrind tampoco lo detiene con el SIGTTOU (en bash igual), y hay que traerlo con `fg` para salir de él.

Básico:

```bash
sleep 30 &                 # [1] PID
sleep 40 &                 # [2] PID
jobs                       # [1]- Running ... [2]+ Running
jobs -l                    # con los PID
jobs -p                    # solo los PID
fg %1                      # sleep 30 en primer plano; Ctrl+Z
jobs                       # [1]+ Stopped
bg                         # [1]+ sleep 30 &
jobs -r; jobs -s           # los que corren / los detenidos
kill %1 %2; jobs           # Terminated
```

Programas interactivos: emacs se detiene al intentar leer el terminal desde segundo plano. Las órdenes, **una a una y con Enter**. Pegadas de golpe, emacs no llega a detenerse antes del `jobs` y la pantalla se queda vacía hasta la siguiente orden; bash hace lo mismo.

```bash
emacs -nw &                # [1]+ Stopped emacs -nw
emacs -nw &                # [2]+ Stopped
jobs                       # los dos Stopped, el último con + y el otro con -
fg %1                      # emacs vuelve y funciona: escribir algo y salir con Ctrl+X Ctrl+C
fg                         # el otro
jobs                       # nada
```

Con un fifo, un trabajo que sigue vivo mientras se hace otra cosa:

```bash
rm -f fifo; mkfifo fifo
ls -lR /usr >fifo 2>&1 &
jobs                       # [1]+ Running   ls -lR /usr > fifo 2>&1 &
cat fifo | cat -e          # la salida del ls con $ al final; cortar con Ctrl+C sin esperar
jobs                       # el ls acaba (Done o Broken pipe) y ya no queda nada
```

Detener y matar:

```bash
ls -Rl / 2>&1              # pulsar Ctrl+Z mientras sale: [1]+  Stopped  ls -Rl / 2>&1
jobs
kill %1                    # o kill PID
jobs                       # Terminated
jobs                       # nada
```

Salir con trabajos detenidos:

```bash
sleep 30                   # Ctrl+Z
exit                       # There are stopped jobs.
exit                       # ahora sí sale (y los mata)
```

### Extra: señales

No están en la hoja, pero el enunciado 5.0 pide *"A correct monitoring of all signals"*.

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

## Bonus

### Shell script

```bash
$EVAL/script.sh            # while, for, if, case, funciones, recursión, heredocs, arrays...
```

Con `.` delante también vale, pero la trampa EXIT salta al cerrar 42sh. Fuera de 42sh, la salida tiene que ser idéntica a la de bash:

```bash
diff <(bash docs/evaluacion/script.sh) <(./42sh docs/evaluacion/script.sh) && echo IGUAL
```

### Additional features

Lo que va más allá de la hoja y del enunciado está en `docs/Mejoras.md`. Para enseñar: arrays y asociativos, `[[ ]]` con `=~`, extglob y globstar, `select`, `coproc`, `trap`, `time`, `declare`, `printf -v`, sustitución de procesos y las opciones del editor de `set -o`.
