# Funciones

Una función es un nombre para una orden compuesta. Se llama como cualquier orden, recibe sus argumentos en `$1`, `$2`..., y su código de salida es el de su última orden o el que dé `return`.

```consola
$ saluda() {
>   local nombre=${1:-mundo}
>   echo "Hola, $nombre ($# argumentos, desde ${FUNCNAME[0]})"
>   return 3
> }
$ saluda; echo $?
Hola, mundo (0 argumentos, desde saluda)
3
$ saluda Ana
Hola, Ana (1 argumentos, desde saluda)
```

`function nombre { ...; }` es la otra forma de definirla. El cuerpo puede ser cualquier orden compuesta: `{ }`, `( )` para que se ejecute en un subshell, un `if`, un bucle...

## Variables locales

Las variables de una función son globales salvo que se declaren con `local` (o `declare` dentro de la función). Una variable local la ven también las funciones a las que se llama desde ahí, como en bash:

```consola
$ x=global
$ interna() { echo "interna ve: $x"; }
$ externa() { local x=local; interna; }
$ externa; echo "fuera: $x"
interna ve: local
fuera: global
```

## Devolver valores

`return` solo devuelve un número de 0 a 255. Para devolver texto, la función lo escribe y se recoge con `$(...)`, o lo deja en una variable cuyo nombre recibe, con `local -n` o `printf -v`:

```consola
$ doble() { echo $(( $1 * 2 )); }
$ r=$(doble 21); echo $r
42
$ en_mayusculas() { local -n destino=$1; destino=${2^^}; }
$ en_mayusculas resultado "sin subshell"; echo $resultado
SIN SUBSHELL
```

## Recursión

Una función puede llamarse a sí misma. `FUNCNEST` limita la profundidad; sin ella, 42sh vigila la pila y, antes de agotarla, da un error y sigue vivo, donde bash se cae.

```consola
$ fact() { (( $1 <= 1 )) && echo 1 || echo $(( $1 * $(fact $(( $1 - 1 ))) )); }
$ fact 20
2432902008176640000
$ FUNCNEST=5; f() { f; }; f
42sh: f: maximum function nesting level exceeded (5)
```

## Ver y borrar funciones

```consola
$ suma() { echo $(( $1 + $2 )); }
$ declare -f suma
suma () 
{ 
    echo $(( $1 + $2 ))
}
$ declare -F
declare -f suma
$ unset -f suma; type suma
42sh: type: suma: not found
```

`export -f nombre` pasa la función al entorno, para que la tengan los 42sh que se lancen desde ahí. `caller` dice desde qué línea y fichero se ha llamado a la función actual, y las variables `FUNCNAME`, `BASH_SOURCE` y `BASH_LINENO` guardan la pila de llamadas entera.
