# Builtins

Un builtin es una orden que hace el propio shell, sin lanzar un programa. Son los de bash, con sus opciones y sus mensajes, más `banner`. La sinopsis de cada uno sale de `help -s`, y `help nombre` da la ayuda completa (en inglés, como la de bash).

Los **especiales** (`.`, `:`, `break`, `continue`, `eval`, `exec`, `exit`, `export`, `readonly`, `return`, `set`, `shift`, `times`, `trap` y `unset`) se distinguen en modo POSIX: un error en ellos termina un script, y sus asignaciones de delante se quedan.

## Órdenes básicas

### cd
Cambia el directorio actual. Sin argumento va a `HOME` y con `-` al anterior. `-L` sigue los enlaces de forma lógica (por defecto) y `-P` resuelve el camino físico; `-e`, con `-P`, falla si no puede saber el directorio actual. Usa `CDPATH`. Ver [Directorios](directorios.md).

### pwd
Escribe el directorio actual: con `-L` (por defecto) tal como se llegó, con `-P` sin enlaces simbólicos.

### echo
Escribe sus argumentos separados por un espacio y con un salto de línea. `-n` no pone el salto de línea, `-e` interpreta las secuencias con `\` (`\n`, `\t`, `\c`...) y `-E` no (por defecto, salvo con `xpg_echo`).

### printf
Escribe con formato, como el `printf` de C: `%s`, `%d`, `%x`, `%f`, `%c`, `%b` (con secuencias de `\`), `%q` (entrecomillado para el shell) y `%(formato)T` (una fecha). Si hay más argumentos que formatos, el formato se repite. `-v var` guarda el resultado en una variable.

### exit
Sale del shell con el código dado, o con el de la última orden.

### logout
Sale de un shell de login.

### type
Dice qué es cada nombre: alias, palabra reservada, función, builtin o fichero. `-t` da solo el tipo, `-p` y `-P` la ruta, y `-a` todas las coincidencias. Ver [Búsqueda de órdenes](busqueda.md).

### true
No hace nada y acaba bien.

### false
No hace nada y acaba mal (código 1).

### :
No hace nada y acaba bien. Sus argumentos se expanden, así que sirve para `: ${x:=valor}`.

### banner
Escribe el logotipo de 42sh. Es propio de 42sh.

## Variables y opciones

### set
Sin argumentos, lista las variables y funciones. Con opciones, activa (`-`) o desactiva (`+`) las de una letra o las de `-o nombre`; `set -o` y `set +o` las listan. Los argumentos que quedan (o los que van tras `--`) pasan a ser `$1`, `$2`... Ver [Opciones](opciones.md).

### shopt
Activa (`-s`) o desactiva (`-u`) las opciones de `shopt`; `-q` no escribe nada y solo da el código, `-p` las lista como órdenes y `-o` usa las de `set -o`. Ver [Opciones](opciones.md).

### export
Exporta variables al entorno de los programas. `-n` deja de exportarlas, `-f` exporta funciones y `-p` las lista.

### unset
Borra variables (`-v`) o funciones (`-f`); sin opción, primero variables. `-n` borra la referencia en sí, no la variable a la que apunta.

### readonly
Marca variables como de solo lectura. `-a` y `-A` para arrays, `-f` para funciones y `-p` las lista.

### declare
Crea variables con atributos o los muestra: `-a` y `-A` arrays, `-i` entero, `-l` y `-u` minúsculas y mayúsculas, `-n` referencia, `-r` solo lectura, `-t` traza, `-x` exportada; `+` quita el atributo. `-p` las muestra como órdenes, `-f` y `-F` las funciones, `-g` crea globales dentro de una función e `-I` hereda los atributos de la variable de fuera. Ver [Variables y arrays](parametros.md).

### typeset
Lo mismo que `declare`.

### local
Crea variables locales de la función en curso, con las opciones de `declare`. `local -` hace locales las opciones de `set`.

### let
Evalúa expresiones aritméticas. Acaba bien si la última no da 0.

### read
Lee una línea y la reparte en variables. Ver [Variables y arrays](parametros.md#leer-valores).

### mapfile
Lee líneas en un array: `-t` quita el salto de línea, `-n` lee como mucho N, `-s` se salta las N primeras, `-O` empieza en otro índice, `-d` usa otro separador, `-u` lee de otro descriptor y `-C` llama a una orden cada `-c` líneas.

### readarray
Lo mismo que `mapfile`.

### getopts
Lee las opciones de un script, una por llamada. Ver [Scripts](scripts.md#argumentos).

### shift
Quita los primeros argumentos posicionales.

## Ejecución

### .
Ejecuta un fichero en el propio shell. Ver [Scripts](scripts.md#leer-otro-fichero-source-y).

### source
Lo mismo que `.`.

### eval
Junta los argumentos y los ejecuta como una orden.

### exec
Sustituye el shell por una orden; sin orden, aplica las redirecciones al shell. `-c` vacía el entorno, `-l` pone un `-` delante de `$0` (login) y `-a nombre` da otro `$0`.

### command
Ejecuta una orden sin buscar funciones ni alias. `-p` usa un `PATH` estándar, `-v` y `-V` dicen qué es, como `type`.

### builtin
Ejecuta un builtin aunque haya una función con su nombre.

### enable
Activa o desactiva (`-n`) builtins; sin argumentos los lista. `-a` los lista todos, con su estado, `-s` solo los especiales. No carga builtins de bibliotecas (`-f` y `-d`), como se explica en [Ausencias](mejoras.md#ausencias).

### return
Sale de una función o de un fichero leído con `.`, con el código dado.

### break
Sale del bucle, o de `n` bucles anidados.

### continue
Pasa a la siguiente vuelta del bucle, o del bucle `n`.

### trap
Ejecuta una orden al llegar una señal o en las trampas `EXIT`, `ERR`, `DEBUG` y `RETURN`. `trap - SEÑAL` la quita, `trap '' SEÑAL` ignora la señal, `-p` las lista y `-l` lista las señales. Una señal que llegaba ignorada al arrancar el shell no se puede atrapar ni restaurar, y se lista como ignorada (en el modo interactivo, solo `SIGINT`, `SIGQUIT` y `SIGTERM`). En un subshell lista las trampas del padre hasta que se cambie alguna.

### caller
Dentro de una función, la línea, la función y el fichero desde donde se la ha llamado; con un número, de más arriba en la pila.

### times
Escribe el tiempo de CPU gastado por el shell y por sus hijos.

### ulimit
Muestra o cambia los límites de recursos del shell y sus hijos: `-n` descriptores, `-s` pila, `-c` ficheros core, `-v` memoria, `-u` procesos, `-t` tiempo de CPU... `-a` los muestra todos, `-S` y `-H` el límite blando y el duro.

### umask
Muestra o cambia la máscara de permisos de los ficheros nuevos, en octal o simbólica (`-S`). `-p` la escribe como orden. El modo simbólico sigue la gramática de `chmod` en POSIX, también con varias acciones por cláusula y copias de permisos (`u=r+w`, `g=u`), que bash no admite.

## Trabajos

### jobs
Lista los trabajos. Ver [Trabajos](trabajos.md).

### fg
Trae un trabajo al primer plano.

### bg
Sigue con un trabajo detenido en segundo plano.

### wait
Espera a que terminen trabajos o procesos, o todos. `-n` espera al siguiente que termine, `-p var` guarda su PID y `-f` espera a que termine de verdad, no solo a que se detenga.

### kill
Manda una señal a procesos o trabajos: `-s NOMBRE`, `-n número` o `-NOMBRE`. `-l` lista las señales o traduce un número a su nombre.

### disown
Quita trabajos de la tabla: el shell ya no los vigila. `-h` los deja en la tabla pero sin mandarles `SIGHUP` al salir, `-a` todos y `-r` solo los que corren.

### suspend
Detiene el shell hasta que reciba `SIGCONT`. Un shell de login no se detiene sin `-f`.

## Historial

### history
Lista y gestiona el historial. Ver [Historial](historial.md).

### fc
Edita, lista o repite órdenes del historial. Ver [Historial](historial.md#history-y-fc).

## Directorios

### dirs
Muestra la pila de directorios: `-v` numerada, `-p` uno por línea, `-l` sin `~`, `-c` la vacía. Ver [Directorios](directorios.md#la-pila-de-directorios).

### pushd
Entra en un directorio y guarda el actual en la pila; `+N` y `-N` la giran y `-n` no cambia de directorio.

### popd
Quita el último directorio de la pila y vuelve a él.

## Alias y tabla hash

### alias
Define o lista alias. Ver [Alias](alias.md).

### unalias
Borra alias; `-a` todos.

### hash
Muestra o gestiona la tabla de rutas de los programas. Ver [Búsqueda de órdenes](busqueda.md#la-tabla-hash).

## Pruebas

### test
Evalúa una condición sobre ficheros, cadenas o números. Ver [Control del flujo](control.md#condiciones).

### [
Lo mismo que `test`, con un `]` al final.

## Autocompletado

### complete
Dice cómo completar los argumentos de una orden: `-W` una lista de palabras, `-F` una función, `-C` una orden, `-A` o las letras (`-f` ficheros, `-d` directorios, `-v` variables...) un tipo de nombres, `-o` opciones como `filenames` o `nospace`. `-p` las lista, `-r` las quita, y `-D`, `-E` e `-I` son para cualquier orden, la línea vacía y la primera palabra. Ver [Autocompletado](autocompletado.md).

### compgen
Genera las opciones que daría `complete` con las mismas opciones, para la palabra dada.

### compopt
Cambia las opciones (`-o` y `+o`) de un completado, también desde dentro de la función de completado en curso.

## Ayuda

### help
Muestra la ayuda de los builtins y las palabras reservadas: `-d` una línea, `-s` la sinopsis, `-m` como una página de manual. `help variables` describe las variables principales.
