# Scripts

Un script es un fichero con órdenes. Se ejecuta con `42sh script`, o directamente si tiene permiso de ejecución y su primera línea dice qué intérprete usar:

```consola
$ printf '#!/usr/bin/env 42sh\necho "soy $0 y me han dado $# argumentos"\n' > hola
$ chmod +x hola; ./hola a b c
soy ./hola y me han dado 3 argumentos
```

Un fichero ejecutable sin `#!` lo ejecuta 42sh en un subshell, como bash.

## Argumentos

| Forma | Qué da |
| --- | --- |
| `$1`, `$2`... `${10}` | Los argumentos |
| `$#`, `"$@"` | Cuántos son, todos |
| `shift [n]` | Quita los `n` primeros (por defecto 1) |
| `set -- a b c` | Cambia los argumentos por `a b c` |

`getopts` lee las opciones de una en una, como los programas de Unix:

```consola
$ cat > opciones.sh << 'FIN'
> while getopts 'vn:' opcion; do
>   case $opcion in
>     v) echo "modo detallado" ;;
>     n) echo "n vale $OPTARG" ;;
>     ?) exit 2 ;;
>   esac
> done
> shift $(( OPTIND - 1 )); echo "resto: $*"
> FIN
$ 42sh opciones.sh -v -n 3 fichero
modo detallado
n vale 3
resto: fichero
$ 42sh opciones.sh -x
opciones.sh: illegal option -- x
```

## Leer otro fichero: `source` y `.`

`. fichero` (o `source fichero`) ejecuta el fichero en el propio shell, no en un hijo: las variables, funciones y alias que defina se quedan. Es como se cargan las configuraciones.

```consola
$ echo 'ajuste=1; util() { echo útil; }' > lib.sh
$ . ./lib.sh; echo $ajuste; util
1
útil
```

Sin `/`, el fichero se busca en el `PATH` y después en el directorio actual (opción `sourcepath`).

## `eval` y `exec`

`eval` junta sus argumentos y los ejecuta como una orden nueva. `exec orden` sustituye el shell por la orden, sin crear un proceso; sin orden, aplica las redirecciones al propio shell.

```consola
$ accion='echo dinámico'; eval "$accion"
dinámico
$ 42sh -c 'exec echo reemplazado; echo esto no sale'
reemplazado
```

## Depurar

| Opción | Qué hace |
| --- | --- |
| `set -x` | Escribe cada orden, ya expandida, antes de ejecutarla, con `PS4` delante |
| `set -v` | Escribe cada línea tal como se lee |
| `set -n` | Lee y comprueba la sintaxis sin ejecutar nada |
| `set -e`, `set -u` | Sale en la primera orden que falla, en la primera variable sin valor |
| `set -o pipefail` | Un pipeline falla si falla cualquiera de sus órdenes |

```consola
$ 42sh -c 'set -x; x=$((1+1)); echo "x vale $x"'
+ x=2
+ echo 'x vale 2'
x vale 2
$ 42sh -c 'set -u; echo $nodefinida; echo nunca'
42sh: line 1: nodefinida: unbound variable
```

Un error de sintaxis se da antes de ejecutar la orden en la que está, con la línea, como en bash:

```consola
$ printf 'echo antes\nif true; then\n' > roto.sh; 42sh roto.sh
antes
roto.sh: line 3: syntax error: unexpected end of file
```
