# Órdenes y pipelines

## Órdenes simples

Una orden simple es una lista de palabras: la primera es el nombre de la orden y las demás sus argumentos. Delante pueden ir asignaciones, que valen solo para esa orden, y en cualquier sitio, redirecciones.

```consola
$ LANG=C date -d @0 -u +%Y
1970
$ HOME=/tmp cd; pwd
/tmp
```

En `HOME=/tmp cd`, `cd` va a `/tmp`, pero `HOME` sigue valiendo lo de antes en la orden siguiente.

El código de salida de cada orden queda en `$?`: 0 es éxito y cualquier otro valor, fallo. Una orden que no existe da 127, y una que existe pero no se puede ejecutar, 126.

## Listas

| Operador | Qué hace |
| --- | --- |
| `a ; b` | Ejecuta `a` y después `b` |
| `a && b` | Ejecuta `b` solo si `a` acaba bien |
| `a || b` | Ejecuta `b` solo si `a` falla |
| `a &` | Ejecuta `a` en segundo plano y sigue sin esperar |
| `! a` | Invierte el código de salida de `a` |

`&&` y `||` tienen la misma precedencia y se agrupan de izquierda a derecha; `;` y `&` separan órdenes completas. Un salto de línea vale como `;`.

```consola
$ true && echo sí || echo no
sí
$ false && echo sí || echo no
no
$ ! false; echo $?
0
```

## Pipelines

`a | b` conecta la salida de `a` con la entrada de `b`. Las órdenes de un pipeline corren a la vez, cada una en su proceso, y el código del pipeline es el de la última. `|&` pasa también la salida de errores.

```consola
$ printf 'pera\nmanzana\npera\n' | sort | uniq -c | sort -rn
      2 pera
      1 manzana
$ ls noexiste |& wc -l
1
$ false | true; echo $? "${PIPESTATUS[@]}"
0 1 0
```

`PIPESTATUS` guarda el código de cada orden del último pipeline. Con `set -o pipefail`, el código del pipeline es el de la última orden que ha fallado. Con `shopt -s lastpipe`, fuera del modo interactivo, la última orden se ejecuta en el propio shell, así que un `read` al final de un pipeline guarda la variable.

## Grupos y subshells

| Forma | Qué hace |
| --- | --- |
| `{ a; b; }` | Agrupa las órdenes en el propio shell: lo que cambian, se queda |
| `( a; b )` | Las ejecuta en un subshell, una copia del shell: lo que cambian, se pierde |

Los dos sirven para redirigir varias órdenes de una vez.

```consola
$ x=1; { x=2; }; ( x=3 ); echo $x
2
$ { echo uno; echo dos; } | wc -l
2
$ (cd /; pwd); pwd | grep -c '^/$'
/
0
```

## `time`

`time` delante de un pipeline mide cuánto tarda, con el formato de `TIMEFORMAT`:

```consola-aprox
$ TIMEFORMAT='%R s'; time sleep 0.1
0.101 s
```
