# Variables

Las variables que el shell pone por sí mismo o que cambian su comportamiento al asignarlas. Son las de bash, salvo `BASH`, `BASH_VERSION` y `BASH_VERSINFO`, que 42sh cambia por `SH42`, `SH42_VERSION` y `SH42_VERSINFO` (ver [Ausencias](mejoras.md#ausencias)). Cualquier otra variable es una variable normal.

## El shell

### SH42
La ruta absoluta del binario de 42sh.

### SH42_VERSION
La versión de 42sh (`1.0`).

### SH42_VERSINFO
Array de solo lectura con las partes de la versión: mayor, menor, revisión, compilación, estado (`release`) y `MACHTYPE`.

### SHELL
La ruta del shell del usuario. Si no viene en el entorno, la de su entrada en `/etc/passwd`.

### SHLVL
Cuántos shells hay anidados: cada 42sh la sube en uno al arrancar.

### BASHPID
El PID del proceso actual. A diferencia de `$$`, en un subshell es el del subshell.

### BASH_SUBSHELL
Cuántos subshells hay anidados en este punto.

### PPID
El PID del padre del shell.

### UID
El usuario real, en número. Solo lectura.

### EUID
El usuario efectivo, en número. Solo lectura.

### GROUPS
Array con los grupos del usuario.

### HOSTNAME
El nombre de la máquina.

### HOSTTYPE
El tipo de procesador (`x86_64`).

### OSTYPE
El sistema operativo (`linux-gnu`).

### MACHTYPE
Procesador, fabricante y sistema (`x86_64-pc-linux-gnu`).

### BASH_EXECUTION_STRING
La orden de `-c`.

### BASH_ARGV0
Leerla da `$0`, y asignarla cambia `$0`.

### SHELLOPTS
Lista de solo lectura, separada por `:`, de las opciones de `set -o` activas. Si viene exportada, se aplican al arrancar.

### BASHOPTS
Lo mismo con las opciones de `shopt`.

### BASH_COMPAT
El nivel de compatibilidad (`5.1`, `51`...). Se refleja con `compat31` a `compat44`, que no tienen efecto (ver [Opciones](opciones.md#compat31)).

### POSIXLY_CORRECT
Asignarla activa el modo POSIX, y `set -o posix` la crea.

### POSIX_PEDANTIC
Igual que `POSIXLY_CORRECT`.

### ENV
En modo POSIX interactivo, el fichero que se lee al arrancar.

### BASH_ENV
Fuera del modo interactivo, el fichero que se lee al arrancar.

### EMACS
Con valor `t` al arrancar, el shell está dentro de `M-x shell` de emacs y no usa el editor de línea.

### INSIDE_EMACS
Igual que `EMACS`; además, los errores salen con el formato de GNU.

## Directorios y búsqueda

### PWD
El directorio actual, tal como se llegó a él.

### OLDPWD
El directorio anterior, el de `cd -`.

### HOME
El directorio del usuario: el de `cd` sin argumentos y el de `~`.

### CDPATH
Directorios, separados por `:`, en los que `cd` busca los nombres relativos.

### DIRSTACK
Array con la pila de directorios de `pushd` y `popd`.

### PATH
Directorios, separados por `:`, en los que se buscan los programas. Asignarla vacía la tabla hash.

### EXECIGNORE
Patrones, separados por `:`, de rutas de programas que la búsqueda no tiene en cuenta.

### BASH_CMDS
Array asociativo con la tabla hash: cada orden y su ruta.

### BASH_ALIASES
Array asociativo con los alias y sus valores.

### GLOBIGNORE
Patrones, separados por `:`, de nombres que la expansión de rutas no da nunca. Con valor, activa `dotglob`.

## Expansión y lectura

### IFS
Los caracteres que separan las palabras en la división en palabras y en `read` (por defecto, espacio, tabulador y salto de línea).

### RANDOM
Un número al azar entre 0 y 32767 cada vez que se lee; asignarla fija la semilla.

### SRANDOM
Un número al azar de 32 bits, de la fuente del sistema.

### SECONDS
Los segundos desde que arrancó el shell, o desde el valor que se le asignó.

### EPOCHSECONDS
Los segundos desde el 1 de enero de 1970.

### EPOCHREALTIME
Lo mismo, con microsegundos.

### LINENO
La línea del script o de la función que se está ejecutando.

### REPLY
Donde deja `read` la línea si no se le da una variable, y `select` lo escrito.

### MAPFILE
Donde deja `mapfile` las líneas si no se le da un array.

### OPTARG
El argumento de la última opción leída con `getopts`.

### OPTIND
El índice del siguiente argumento que leerá `getopts`.

### OPTERR
Con `0`, `getopts` no escribe sus mensajes de error.

### BASH_REMATCH
Array con lo que coincidió con `=~` en `[[ ]]`: el total y cada grupo.

### PIPESTATUS
Array con el código de cada orden del último pipeline.

### COPROC
El array de descriptores del coproceso sin nombre (y `COPROC_PID` su PID).

### TMPDIR
El directorio de los ficheros temporales de los heredocs.

### TMOUT
En modo interactivo, segundos de espera en el prompt antes de salir; en `read` y `select`, el tiempo de espera por defecto.

### FUNCNEST
La profundidad máxima de llamadas a funciones.

### TIMEFORMAT
El formato de `time`: `%R` real, `%U` usuario, `%S` sistema, `%P` porcentaje de CPU, con un dígito de precisión (`%3R`) y `l` para minutos (`%lR`).

### LANG
El idioma por defecto, para las categorías que no fija ninguna `LC_`.

### LC_ALL
Fija todas las categorías del idioma.

### LC_COLLATE
El orden de las cadenas, de los rangos de los patrones y de la expansión de rutas.

### LC_CTYPE
Qué es una letra, una cifra o un carácter multibyte.

### LC_MESSAGES
El idioma de los mensajes.

### LC_NUMERIC
El formato de los números de `printf`.

### LC_TIME
El formato de las fechas.

### TEXTDOMAIN
El dominio de traducción de `$"..."`. 42sh no traduce: la acepta como bash.

### TEXTDOMAINDIR
El directorio de las traducciones de `$"..."`.

### TZ
La zona horaria de las fechas del prompt, `printf %T` y `HISTTIMEFORMAT`.

## Prompt y terminal

### PS0
Se escribe después de leer cada orden y antes de ejecutarla.

### PS1
El prompt principal. Ver [El prompt](prompt.md).

### PS2
El prompt de las líneas que continúan una orden (`> `).

### PS3
El prompt de `select` (`#? `).

### PS4
Lo que va delante de cada línea de `set -x` (`+ `).

### PROMPT_COMMAND
Orden, o array de órdenes, que se ejecuta antes de cada `PS1`.

### PROMPT_DIRTRIM
Cuántos directorios se dejan en `\w` y `\W`.

### TERM
El tipo de terminal, para buscar sus capacidades en terminfo.

### COLUMNS
El ancho del terminal, que el shell pone al día con `checkwinsize`.

### LINES
El alto del terminal.

### IGNOREEOF
Cuántos ++ctrl+d++ seguidos se ignoran antes de salir; con ella, `ignoreeof` está activa.

### ignoreeof
Igual que `IGNOREEOF`.

### MAIL
Fichero de correo que se vigila en modo interactivo.

### MAILPATH
Ficheros de correo, separados por `:`, con un mensaje propio tras `?`.

### MAILCHECK
Cada cuántos segundos se mira el correo (60).

### auto_resume
Escribir el nombre de un trabajo detenido lo trae al primer plano (`exact`, `substring` o el principio).

## Historial

### HISTFILE
El fichero del historial (`~/.42sh_history`).

### HISTSIZE
Cuántas entradas se guardan en memoria.

### HISTFILESIZE
Cuántas entradas se guardan en el fichero.

### HISTCONTROL
`ignorespace`, `ignoredups`, `ignoreboth` y `erasedups`. Ver [Historial](historial.md#variables).

### HISTIGNORE
Patrones, separados por `:`, de órdenes que no se guardan.

### HISTTIMEFORMAT
Formato de `strftime` para la fecha de cada entrada en `history`.

### HISTCMD
El número en el historial de la orden actual.

### histchars
Los caracteres de la expansión del historial: el de los eventos (`!`), el de la sustitución rápida (`^`) y el de los comentarios (`#`).

### FCEDIT
El editor de `fc` (si no, `EDITOR`, y si no, `vi`).

## Autocompletado

### COMP_WORDS
En una función de completado, array con las palabras de la línea.

### COMP_CWORD
El índice en `COMP_WORDS` de la palabra del cursor.

### COMP_LINE
La línea entera.

### COMP_POINT
La posición del cursor en la línea.

### COMP_TYPE
El tipo de completado: `9` (++tab++), `63` (lista), `33`, `37` o `64`.

### COMP_KEY
La tecla que ha lanzado el completado.

### COMPREPLY
Donde deja la función de completado las opciones.

### COMP_WORDBREAKS
Los caracteres que separan las palabras al completar.

### FIGNORE
Sufijos, separados por `:`, de nombres que no se ofrecen al completar ficheros.

### HOSTFILE
El fichero de nombres de máquina para completar detrás de `@` (si no, `/etc/hosts`).

## Funciones y depuración

### FUNCNAME
Array con la pila de llamadas: la función actual primero.

### BASH_SOURCE
Array con el fichero de cada función de `FUNCNAME`.

### BASH_LINENO
Array con la línea desde la que se llamó a cada función de `FUNCNAME`.

### BASH_ARGV
Con `extdebug`, array con los argumentos de cada llamada, del último al primero.

### BASH_ARGC
Con `extdebug`, cuántos argumentos tiene cada llamada.

### BASH_COMMAND
La orden que se está ejecutando, o la que ha disparado la trampa.

### BASH_XTRACEFD
El descriptor al que va la salida de `set -x`.

### CHILD_MAX
Cuántos estados de procesos ya terminados se recuerdan para `wait PID` (hasta 32768).
