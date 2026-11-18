# Hoja de evaluación

La hoja con la que se evaluará el proyecto no se puede ver hasta entregarlo. Esta es una suposición hecha con lo que hay: las dos hojas antiguas de la intra (la *básica*, sin fecha, y la *modular*, de enero de 2020, las dos de versiones anteriores del proyecto; ya no están en el repositorio: todo lo que probaban está aquí) y el enunciado 5.0, que es lo único que obliga. Sigue el orden del enunciado: parte obligatoria, módulos (hay que tener al menos 6) y bonus. Cada sección dice de dónde salen sus pruebas: *básica*, *modular* o *enunciado* (lo que pide el enunciado y ninguna hoja prueba).

Las reglas de las dos hojas son las mismas: un crash o una sola fuga de memoria es un 0, y cada sección vale si pasan todas sus pruebas. Los módulos solo se miran si la parte obligatoria está perfecta, y el bonus si además lo están los módulos.

**Cómo usarla.** Cada bloque `bash` se pega en 42sh tal cual; lo que va después de `#` dice qué tiene que salir. Lo pegado no se ejecuta hasta pulsar Enter, como en bash. Los bloques `text` llevan teclas o texto que se escribe a mano. Todas las salidas que no dependen de la máquina se han comparado con bash 5.2.

## Preparación

```bash
make
./42sh                                  # o tests/evaluacion/lanzar.sh: bajo valgrind, con HOME=/tmp/42sh-evaluacion
```

Dentro de 42sh, lanzado desde la raíz del repositorio (con `lanzar.sh`, `EVAL` ya está puesta). Las pruebas trabajan en `/tmp/eval`; si alguna sale de 42sh, se vuelve a lanzar y se pega este bloque otra vez:

```bash
EVAL=${EVAL:-$PWD/tests/evaluacion}; rm -rf /tmp/eval; mkdir /tmp/eval; cd /tmp/eval
```

**Memoria** (*básica, modular*). La básica pide vigilarla con `top`; la modular, con valgrind. En otro terminal:

```bash
top -p "$(pgrep -n 42sh)"               # la memoria (RES) no debe crecer de una orden a otra
```

```bash
valgrind --leak-check=full --show-leak-kinds=all --track-fds=yes --trace-children=yes -q ./42sh
```

Con `--trace-children=yes` valgrind avisa también de las fugas de los programas que lanza 42sh (`ls`, `emacs`...), que no son nuestras: `lanzar.sh` las suprime con `tests/valgrind/programas.supp`. `README.md` explica cómo leer lo que sale.

## Parte obligatoria

### Órdenes y PATH

*básica, modular*

```bash
foo                        # 42sh: foo: command not found
echo ${?}                  # 127
/etc/hosts                 # 42sh: /etc/hosts: Permission denied
echo ${?}                  # 126
/bin/ls
ls -alF
/bin/ls -l -a -F
ls -z; echo ${?}           # el error de ls, y 2
unset PATH; ls             # 42sh: ls: No such file or directory
/bin/ls                    # funciona
export PATH=/bin:/usr/bin; ls          # funciona
emacs                      # se abre; salir con Ctrl+X Ctrl+C
```

Hace falta emacs en modo texto (`sudo apt install emacs-nox`); si abre una ventana, `emacs -nw`.

### Espacios y tabuladores

*básica, modular*

Enter con la línea vacía, con un espacio y con espacios y tabuladores: no pasa nada y vuelve el prompt. `Tab` completa, como en bash: un tabulador de verdad se escribe con `Ctrl+V Tab`, o se pega. Cada línea de este bloque, salvo la primera, tiene tabuladores reales; se pegan de una en una:

```text
 
 	 	
	 	 /bin/ls	 -l 	 -A	 
```

### Edición de línea

*básica; enunciado: "Full edition of commands line"*

En modo emacs, el de por defecto. Se pega sin Enter y se prueba con las teclas:

```text
echo uno dos tres cuatro cinco
```

```text
←  →                       mover el cursor; escribir o borrar en medio de la línea
Inicio  Fin                principio y final
↑  ↓                       historial
Ctrl+←  Ctrl+→             palabra a palabra
Ctrl+W, Ctrl+Y             corta la palabra de detrás y la pega
```

Varias líneas: una orden más larga que el terminal se edita entera (`Ctrl+A` sube a su principio), y una con comillas abiertas sigue en la línea siguiente.

```bash
echo aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa fin
```

### Redirecciones y agregación

*básica, modular; enunciado: `>`, `>>`, `<`, `<<`, `>&`, `<&`*

```bash
echo "Testing redirections," > test.txt; echo "with multiple lines" >> test.txt; cat test.txt
wc -c < test.txt                       # 42
ls / > ls_out; cp ls_out dos; < ls_out cat -e >> dos; cat dos   # dos listados de /, el segundo con $
echo 1 >out >&2 2>err      # 1
echo 2 >out 2>err; cat err; cat out    # 2
echo non-standard fd >&4 > dup_fd      # 42sh: 4: Bad file descriptor
cat <&4                    # 42sh: 4: Bad file descriptor
cat <&- abc                # cat: abc: No such file or directory
rm nosuchfile 2>&-         # nada
rm nosuchfile 2>&1 | cat -e            # rm: cannot remove 'nosuchfile': No such file or directory$
echo "No dollar character" 1>&2 | cat -e   # No dollar character (sin $)
ls doesnotexist . 2>&1 >/dev/null      # el error sale
ls doesnotexist . >/dev/null 2>&1      # nada
echo out >&-; echo out2    # 42sh: echo: write error: Bad file descriptor, y out2
exec 4>fd4; echo cuatro >&4; exec 4>&-; cat fd4   # cuatro
```

La modular hace `< ls_out cat -e >> ls_out`, que en macOS funciona: el `cat` de GNU se niega (`input file is output file`), también con bash, y por eso va a otro fichero. También da `non-standard fd$` en la prueba del descriptor 4: la intra se comía lo que iba entre `<` y `>`, y la orden está incompleta. Con el 4 sin abrir, bash da el mismo error. El mensaje de `rm` de la básica es el de macOS (`rm: nosuchfile: ...`): lo escribe `rm`, no el shell.

### Heredoc

*básica, modular*

Cada bloque se pega entero, con su delimitador:

```text
cat << END
hello world
and good
morning!
END
```

```text
cat << EO\
F
hi
EOF
```

```text
cat > heredoc-append << FIN
abc
FIN
cat -e >> heredoc-append << FIN
def
ghi
FIN
cat heredoc-append
```

Sale `abc`, `def$` y `ghi$`.

```text
(cat <<EOF | sort | cat -e
abd
abc
abb
EOF
)
```

Sale `abb$`, `abc$` y `abd$`.

```text
cd /tmp; sort << EOF | cat -e > sorted_poem ; sed -e 's/Roses/Turnips/' < sorted_poem > better_poem; cd -; echo "I prefer turnips anyway" >> /tmp/better_poem; cat /tmp/better_poem
Roses are red
Violets are blue
All my base are belong to you
I love you
EOF
```

Sale el `cd -` (`/tmp/eval`) y el poema ordenado, con `$`, `Turnips` y la última línea sin `$`.

### Pipes y `;`

*básica, modular*

```bash
ls | cat -e
ls | sort -r | cat -e
base64 /dev/urandom | head -c 1000 | grep 42 | wc -l | sed -e 's/1/Yes/g' -e 's/0/No/g'   # Yes o No
ps a | grep base64 | grep -v grep      # nada: no queda ningún base64 colgado
ls -1; touch newfile; ls -1            # la segunda lista tiene newfile de más
exit 1 | exit 2 | exit 3; echo "stayin' alive"   # stayin' alive, y 42sh sigue
mkdir test ; cd test ; ls -a ; ls | cat | wc -c > fifi ; cat fifi   # . .. y 5
cd /tmp/eval
```

### Builtins `cd`, `echo`, `type` y `exit`

*básica, modular; enunciado: con las opciones de POSIX*

```bash
echo "It works"
echo It works
echo -n sin salto; echo    # sin salto
cd /tmp; /bin/pwd          # /tmp
cd /; cd tmp; /bin/pwd     # /tmp (ruta relativa)
cd; /bin/pwd               # $HOME
cd -; /bin/pwd             # cd - escribe /tmp, y pwd /tmp
cd /bin; cd -; pwd         # /tmp
cd ~/; /bin/pwd            # $HOME
cd -L /tmp; cd -P ..; pwd  # / (en macOS, /private)
CDPATH=/usr; cd lib; pwd; unset CDPATH   # /usr/lib dos veces: cd la escribe al encontrarla por CDPATH
cd -z; echo ${?}           # 42sh: cd: -z: invalid option, el uso, y 2
cd /tmp/eval
type type ls               # type is a shell builtin, ls is /usr/bin/ls (o hashed)
exit 1 2 3                 # 42sh: exit: too many arguments, y no sale
echo ${?}                  # 1
```

Las de `exit` que salen, cada una con 42sh lanzado de nuevo y comprobando el código en la shell de fuera:

```bash
echo abc; exit; echo def   # abc, y sale; fuera, echo $? da 0
```

```bash
exit abc                   # 42sh: exit: abc: numeric argument required, y sale con 2
```

```bash
exit 999999999999999999999999999999999999999999   # numeric argument required, y sale con 2
```

### Operadores `&&` y `||`

*básica, modular*

```bash
ls -l && ls                # las dos
ls something || ls         # el error y después ls
ls || ls something         # solo el primero
ls doesnotexist || echo "Notice me senpai"; echo ${?}   # el error, Notice me senpai y 0
echo 'No error' || echo 'You cant see me'                # No error
false && echo foo || echo bar          # bar
true || echo foo && echo bar           # bar
```

### Variables internas y entorno

*básica, modular; enunciado: `name=value`, `export`, `set`, `unset`, `HOME=/tmp cd`, `${}` y `${?}`*

La básica pedía `setenv` y `unsetenv`, que el enunciado 5.0 descarta (*"exclusive to the CSH shell family"*): aquí son `export` y `unset`.

```bash
a=hello b=world; b=42 echo ${a}_${b} && echo ${b}   # hello_world y world
directory=/ ls_opt=-atr; ls ${ls_opt} ${directory}  # ls -atr de /
echo ${empty}|cat -e       # $
set | grep -E '^(a|b)='    # a=hello b=world
env | grep -E '^(a|b)='    # nada: no están exportadas
export b; printenv b       # world
/usr/bin/env | grep '^b='  # b=world
ONESHOT= env | grep ONESHOT            # ONESHOT=
env | grep ONESHOT         # nada
HOME=/tmp cd; pwd          # /tmp
cd /tmp/eval
unset a b; set | grep -E '^(a|b)='     # nada
unset a b; echo ${?}       # 0: unset de algo que no existe no es un error
true; echo ${?}; false; echo ${?}      # 0 y 1
export -p | head -3        # declare -x ...
```

### Control de trabajos

*básica, modular; enunciado: `jobs`, `fg`, `bg` y `&`*

Sin valgrind: con `valgrind --trace-children=yes`, `Ctrl+Z` no detiene nada, ni en 42sh ni en bash. Línea a línea.

```bash
sleep 30 &                 # [1] PID
jobs                       # [1]+  Running  sleep 30 &
fg                         # sleep 30 en primer plano
```

Pulsar `Ctrl+Z` (sale `[1]+  Stopped  sleep 30`) y después:

```bash
bg                         # [1]+ sleep 30 &
kill %1                    # [1]+  Terminated  sleep 30
```

Con un fifo y varios emacs (*modular*):

```bash
mkfifo fifo; ls -lR /usr >fifo 2>&1 &
emacs -nw &                # [2]+  Stopped  emacs -nw
emacs -nw &                # [3]+  Stopped  emacs -nw
jobs                       # el ls Running y los dos emacs Stopped
fg %2                      # emacs vuelve y funciona: salir con Ctrl+X Ctrl+C
fg %3                      # el otro, igual
cat fifo | cat -e          # la salida del ls con $; cortar con Ctrl+C
jobs                       # el ls acaba (Done o Broken pipe), y después nada
```

Detener y matar (*modular*). La hoja lo mata por su PID: `kill PID` manda SIGTERM, que a un proceso detenido no le llega hasta que sigue (en bash igual), así que con el PID es `kill -9 PID`; `kill %1` lo despierta y lo termina:

```bash
ls -Rl / 2>&1              # pulsar Ctrl+Z mientras sale: [1]+  Stopped
kill %1                    # [1]+  Terminated
ps a | grep "ls -Rl /" | grep -v grep  # nada
```

Salir con trabajos detenidos:

```bash
sleep 30                   # pulsar Ctrl+Z
exit                       # There are stopped jobs.
```

### Señales

*modular; enunciado: "A correct monitoring of all signals"*

```bash
python3 -c 'import os, signal; os.kill(os.getpid(), signal.SIGSEGV)'   # Segmentation fault (core dumped)
sh -c 'kill -KILL $$'      # Killed
. $EVAL/senales.sh         # un hijo muere con cada señal: aviso como bash; la última, SIGINT, corta el fichero
```

```text
Ctrl+C con el prompt vacío            vuelve a salir un prompt vacío
cat, Enter, Ctrl+\                    Quit (core dumped) y el prompt
sleep 100, Enter, Ctrl+C              el prompt; echo $? da 130
```

## Parte modular

El enunciado pide al menos 6 de estos módulos; 42sh los tiene todos. La modular tenía un fichero de pruebas para cada uno (`42sh.quoting.txt`...) que no se conserva: lo de aquí sale del enunciado y de sus "tests adicionales".

### Inhibidores

*modular, básica*

```bash
echo "a\"b" 'c\d' e\ f     # a"b c\d e f
echo "\\'abcd\\'"          # \'abcd\'
echo \'                    # '
echo "$HOME" '$HOME' \$HOME            # tu HOME, $HOME y $HOME
```

Sin comentarios: tras la primera línea sale el prompt de continuación (`> `).

```text
echo "
hola mundo"
```

```text
echo '
hola mundo'
```

```text
echo foo\
bar
```

Salen una línea vacía y `hola mundo` dos veces, y `foobar`.

### Globbing

*modular, básica; enunciado: `*`, `?`, `[]`, `!`, intervalos y `\`*

En el código no hay `glob(3)` ni `fnmatch(3)`: el motor es `src/expansion/pattern.c` y las rutas, `src/expansion/glob.c`.

```bash
mkdir g; cd g; touch a1 a2 b1 bb
echo *                     # a1 a2 b1 bb
echo a?                    # a1 a2
echo [ab]1                 # a1 b1
echo [!a]?                 # b1 bb
echo [a-b][0-9]            # a1 a2 b1
echo x{1..3}               # x1 x2 x3
echo \* '*' "a?"           # * * a?
echo {a,[!a]}? *1          # a1 a2 b1 bb a1 b1
cd /tmp/eval
```

### Tilde y formatos de parámetros

*modular; enunciado: `~` y los nueve formatos*

```bash
echo ~ ~root               # tu HOME y /root
unset v; echo ${v:-def} [$v]           # def []
echo ${v:=asig} $v         # asig asig
echo ${v:+alt}             # alt
echo ${w:?no definida}     # 42sh: w: no definida
f=archivo.tar.gz; echo ${#f}           # 14
echo ${f%.*} ${f%%.*}      # archivo.tar archivo
echo ${f#*.} ${f##*.}      # tar.gz gz
```

### Grupos y subshells

*modular; enunciado: `()` y `{}`*

```bash
(cd /; pwd); pwd           # / y /tmp/eval
x=fuera; (x=dentro); echo $x           # fuera
{ x=dentro; }; echo $x     # dentro
{ echo a; echo b; } | wc -l            # 2
(exit 3); echo $?          # 3
()                         # syntax error near unexpected token `)'
(echo a|)                  # syntax error near unexpected token `)'
(; echo b)                 # syntax error near unexpected token `;'
(echo c; ())               # syntax error near unexpected token `)'
```

### Sustitución de órdenes

*modular, básica; enunciado: `$()`*

```bash
echo `ls -l`               # la salida de ls -l en una línea
echo $(echo uno `echo dos`)            # uno dos
echo "$(printf 'a\nb')"    # a y b en dos líneas
```

### Expansión aritmética

*modular; enunciado: `++ -- + - * / % <= >= < > == != && ||`*

```bash
i=5; echo $((i++)) $i $((--i))         # 5 6 5
echo $((2+3*4)) $((7/2)) $((7%2))      # 14 3 1
echo $((1<2)) $((2>=3)) $((1==1)) $((1!=1))   # 1 0 1 0
echo $((1&&0)) $((0||1))   # 0 1
echo "$((1+1))" '$((1+1))' # 2 $((1+1))
echo $((999999999999999999999999999999999 + 1))   # 4089650035136921600, como bash (desborda)
echo $((1/0))              # 42sh: 1/0: division by 0 (error token is "0")
```

### Sustitución de procesos

*modular; enunciado: `<()` y `>()`*

```bash
cat <(echo dentro)         # dentro
diff <(echo a) <(echo b)   # 1c1, < a, --- y > b
echo hola > >(cat -e)      # hola$
```

### Historial

*modular, básica; enunciado: `!!`, `!word`, `!number`, `!-number`, fichero, `fc` y `Ctrl+R`*

Línea a línea: cada `!` se expande al leer la línea.

```bash
echo uno
echo dos
!!                         # echo dos
fc -l                      # el historial numerado
!-4                        # echo uno
!ec                        # echo uno: la última que empieza por ec
fc -s uno=tres echo        # echo tres: la última echo, cambiando uno por tres
```

```bash
!N                         # cambiar N por el número de echo uno en fc -l
```

```text
↑  ↓                       recorren el historial
Ctrl+R uno                 aparece echo uno; Enter la ejecuta, Ctrl+R busca la anterior, Ctrl+G cancela
exit, y lanzar 42sh otra vez, ↑    siguen las órdenes de antes
```

`fc -e vim -1 -10` abre en vim las 10 últimas órdenes: dejar un par de líneas (`echo editado`) y guardar con `:wq`; se ejecutan. Al final, `history -c; history` lo deja vacío.

### Autocompletado

*modular, básica; enunciado: órdenes, builtins, ficheros y variables, según el contexto*

Se pega lo que va antes de `<Tab>` y se pulsa `Tab`:

```text
mkdi<Tab>                  mkdir (del PATH)
unali<Tab>                 unalias (builtin)
ls /sbin/<Tab><Tab>        solo lo que hay en /sbin
echo $HO<Tab>              echo $HOME
```

```bash
abc=def
```

```text
echo ${a<Tab>              echo ${abc}
```

```bash
unset abc
```

```text
echo ${a<Tab>              ya no ofrece abc
```

### Modos vi y emacs

*modular; enunciado: `set -o`, y los atajos de cada modo*

La modular pide `set -o readline`, que ni el enunciado 5.0 ni bash tienen: el modo se llama `emacs`.

```bash
set -o vi; set -o | grep -E '^(vi|emacs)'      # vi on
set -o emacs; set -o | grep -E '^(vi|emacs)'   # emacs on
```

Para cada atajo, pegar `echo uno dos tres` sin Enter y probar.

```text
Emacs (set -o emacs)
Ctrl+B  Ctrl+F             un carácter atrás / adelante
Ctrl+P  Ctrl+N             orden anterior / siguiente
Ctrl+_                     deshacer
Ctrl+T                     intercambia los dos caracteres del cursor
Alt+T                      intercambia las dos palabras del cursor
```

```text
Vi (set -o vi; Esc pasa a modo comando)
h l  j k                   carácter izquierda / derecha, orden siguiente / anterior
w W e E b B                por palabras
^ $ 0  3|                  primer no blanco, final, principio, columna 3
f F + letra  ; ,           a la letra, y repetir hacia delante / atrás
i I a A                    insertar antes, al principio, después, al final
r R                        sustituir un carácter / hasta Esc
c C S  (cw)                cambiar palabra, hasta el final, la línea
x X  d D  (dw dd)          borrar carácter, el de antes, palabra o línea, hasta el final
y Y  p P  (yw yy)          copiar, y pegar después / antes
u U                        deshacer el último cambio / todos
#                          comenta la línea y la guarda en el historial
v                          abre la línea en vi; al guardar, se ejecuta
```

### `alias` y `unalias`

*modular*

```bash
alias ll='ls -l'
ll                         # ls -l (en la misma línea que el alias no vale, como en bash)
alias ll                   # alias ll='ls -l'
alias                      # todos
unalias ll; ll             # 42sh: ll: command not found
alias =x                   # 42sh: alias: =x: not found
alias /=x                  # 42sh: alias: `/': invalid alias name
alias -=x                  # 42sh: alias: -=: invalid option, y el uso
```

### Tabla hash

*modular*

```bash
hash -r; ls > /dev/null; hash          # hits 1, /usr/bin/ls
type ls                    # ls is hashed (/usr/bin/ls)
hash -r; hash              # hash: hash table empty
```

### `test`

*modular; enunciado: los operadores y un operando solo*

Cada orden da 0 (verdadero):

```bash
test -b /dev/loop0; echo $?            # bloque (si existe; si no, otro de /dev)
test -c /dev/null; echo $?             # carácter
test -d /tmp; echo $?                  # directorio
test -e /etc/hosts; echo $?            # existe
test -f /etc/hosts; echo $?            # fichero normal
test -g /usr/bin/expiry; echo $?       # setgid
ln -sf /tmp enlace; test -L enlace; echo $?   # enlace simbólico
mkfifo tubo; test -p tubo; echo $?     # fifo
test -r /etc/hosts; echo $?            # se puede leer
test -S /run/systemd/journal/socket; echo $?   # socket (si existe)
test -s /etc/hosts; echo $?            # no vacío
test -u /usr/bin/passwd; echo $?       # setuid
test -w /tmp; echo $?                  # se puede escribir
test -x /bin/ls; echo $?               # se puede ejecutar
test -z ""; echo $?                    # cadena vacía
test a = a; echo $?
test a != b; echo $?
test 1 -eq 1; echo $?
test 1 -ne 2; echo $?
test 2 -ge 1; echo $?
test 1 -lt 2; echo $?
test 1 -le 1; echo $?
test ! -d /etc/hosts; echo $?
test abc; echo $?                      # un operando solo: 0 si no está vacío
```

```bash
test ""; echo $?           # 1
test zzz -eq; echo $?      # 42sh: test: zzz: unary operator expected, y 2 (error: más de 1)
```

## Bonus

*básica, modular; enunciado*

### Shell script

```bash
$EVAL/script.sh            # while, for, if, case, funciones, recursión, heredocs, arrays...
diff <(bash $EVAL/script.sh) <($EVAL/script.sh) && echo IGUAL   # IGUAL: la salida es la de bash
```

### Completado de parámetros

```bash
_ramas() { COMPREPLY=($(compgen -W "main desarrollo pruebas" -- "$2")); }; complete -F _ramas cambia
```

```text
cambia d<Tab>              cambia desarrollo
cambia <Tab><Tab>          las tres
cd <Tab><Tab>              solo directorios
```

### POSIX

```bash
set -o posix; set -o | grep posix      # posix on
```

### Lo demás

La básica deja puntuar de 0 a 5 lo que el proyecto tenga de más. Está en `docs/manual/paginas/mejoras.md`; una muestra:

```bash
[[ abc123 =~ ^([a-z]+)([0-9]+)$ ]] && echo ${BASH_REMATCH[2]}   # 123
declare -A edad=([ana]=30); echo ${edad[ana]}                    # 30
```

## Lo que las hojas antiguas piden y el enunciado no

- Un fichero `author` (*básica*): el enunciado 5.0 no lo menciona.
- `setenv` y `unsetenv` (*básica*): el enunciado los descarta; son `export` y `unset`.
- `set -o readline` (*modular*): el modo es `emacs`, como en bash.
- Lo que es de macOS (*modular*): `/private` (en Linux, `cd -P ..` desde `/tmp` da `/`), `/sbin/yubikey_shell` (cualquier fichero sin permiso de ejecución, como `/etc/hosts`), `leaks` (valgrind) y los mensajes de `ls` y `rm`.
