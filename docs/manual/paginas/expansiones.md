# Expansiones

Antes de ejecutar una orden, sus palabras se expanden. El orden es siempre el mismo, el de bash:

1. **Llaves**: `{a,b}` y `{1..5}`.
2. **Tilde**: `~` y `~usuario`.
3. **Parámetros y variables**, **sustitución de órdenes** y **aritmética**, de izquierda a derecha.
4. **Sustitución de procesos**: `<(...)` y `>(...)`.
5. **División en palabras**, en lo que salió del paso 3 sin comillas.
6. **Rutas**: `*`, `?` y `[...]`.
7. **Quitar las comillas**.

## Llaves

```consola
$ echo pre{a,b,c}post {1..5} {05..10..2} {a..e}
preapost prebpost precpost 1 2 3 4 5 05 07 09 a b c d e
$ echo {x,y}{1,2}
x1 x2 y1 y2
```

## Tilde

`~` es `$HOME`, `~usuario` el directorio de ese usuario, `~+` el directorio actual y `~-` el anterior (`$OLDPWD`). También vale detrás de `=` y de `:` en una asignación (`PATH=~/bin:$PATH`).

## Parámetros

`$nombre` o `${nombre}` dan el valor de una variable. Las llaves permiten además operar sobre el valor:

| Forma | Qué da |
| --- | --- |
| `${x:-palabra}` | El valor, o `palabra` si `x` no existe o está vacía |
| `${x:=palabra}` | Igual, y además asigna `palabra` a `x` |
| `${x:?mensaje}` | El valor, o un error con el mensaje si no existe o está vacía |
| `${x:+palabra}` | `palabra` si `x` tiene valor, y nada si no |
| `${#x}` | La longitud del valor |
| `${x#patrón}`, `${x##patrón}` | Quita del principio lo más corto / lo más largo que coincide |
| `${x%patrón}`, `${x%%patrón}` | Quita del final lo más corto / lo más largo que coincide |
| `${x/a/b}`, `${x//a/b}` | Cambia la primera / todas las apariciones de `a` por `b` (`/#a` al principio, `/%a` al final) |
| `${x:inicio:longitud}` | Una parte del valor |
| `${x^}`, `${x^^}`, `${x,}`, `${x,,}` | Primera letra o todas en mayúsculas / en minúsculas (`${x~~}` las invierte) |
| `${!x}` | El valor de la variable cuyo nombre está en `x` |
| `${!prefijo*}` | Los nombres de las variables que empiezan por `prefijo` |
| `${x@Q}`, `${x@E}`, `${x@P}`, `${x@A}`, `${x@a}`, `${x@U}`, `${x@L}`, `${x@u}`, `${x@K}` | Transformaciones: entrecomillado, secuencias de `$'...'`, como un prompt, como una asignación, los atributos, mayúsculas... |

Sin los dos puntos (`${x-palabra}`), las cuatro primeras solo miran si la variable existe, no si está vacía.

```consola
$ f=/home/ana/informe.final.txt
$ echo ${f##*/} ${f%.*} ${f%%.*} ${f#*.}
informe.final.txt /home/ana/informe.final /home/ana/informe final.txt
$ echo ${#f} ${f:6:3} ${f/ana/eva} ${f^^}
27 ana /home/eva/informe.final.txt /HOME/ANA/INFORME.FINAL.TXT
$ unset v; echo "${v:-por defecto}" "[${v}]" "${v:=asignada}" "[$v]"
por defecto [] asignada [asignada]
$ echo "${nada:?no tiene valor}"
42sh: nada: no tiene valor
$ s="it's"; echo ${s@Q}
'it'\''s'
```

### Parámetros especiales

| Parámetro | Qué es |
| --- | --- |
| `$0` | El nombre del shell o del script |
| `$1` ... `$9`, `${10}` | Los argumentos posicionales |
| `$#` | Cuántos argumentos hay |
| `$@`, `$*` | Todos los argumentos (`"$@"`, uno por palabra; `"$*"`, todos en una, unidos por el primer carácter de `IFS`) |
| `$?` | El código de salida de la última orden |
| `$$` | El PID del shell (en un subshell, el del shell padre) |
| `$!` | El PID del último trabajo en segundo plano |
| `$-` | Las opciones de una letra activas |
| `$_` | El último argumento de la orden anterior |

## Sustitución de órdenes

`$(orden)` se cambia por lo que la orden escribe, sin los saltos de línea del final. La forma antigua, `` `orden` ``, también vale. La orden se ejecuta en un subshell.

```consola
$ echo "Hay $(printf 'a\nb\nc\n' | wc -l) líneas"
Hay 3 líneas
$ fecha=$(date -d @86400 -u +%F); echo "$fecha"
1970-01-02
```

`$((` empieza una aritmética, pero si su `)` no va seguido de otro, era un `$(` con un subshell dentro, como en `$((echo a); (echo b))`. Entonces, como en bash, el final se busca contando paréntesis y comillas, sin comentarios, y un final de la entrada se da en la línea del `$((`. Al expandirlo, el texto se lee como órdenes; si un comentario se come el `)` que lo cerraba, la orden se descarta con `bad substitution` y la palabra entera:

```consola
$ echo $((echo a); (echo b))
a b
$ 42sh -c 'echo x$((echo a #) )y; echo no'
42sh: line 1: bad substitution: no closing `)' in x$((echo a #) )y
```

## Aritmética

`$(( expresión ))` calcula con enteros de 64 bits, con los operadores de C y su precedencia: `+ - * / % **`, `++ --`, `<< >>`, `& | ^ ~`, `< <= > >= == !=`, `&& || !`, `?:`, `=` y `+=`, `-=`... y la coma. Dentro, las variables se pueden escribir sin `$`. Los números pueden ir en octal (`017`), hexadecimal (`0x1F`) o cualquier base (`2#1011`). `$[ ]` es la forma antigua.

```consola
$ i=5; echo $(( i * 2 + 1 )) $(( i++ )) $i $(( 2 ** 10 )) $(( 0x1F + 2#11 )) $(( i > 3 ? 1 : 0 ))
11 5 6 1024 34 1
$ echo $(( 7 / 0 ))
42sh: 7 / 0 : division by 0 (error token is "0 ")
```

## Sustitución de procesos

`<(orden)` se cambia por el nombre de un fichero (`/dev/fd/63`) del que se lee lo que la orden escribe; `>(orden)` por uno en el que lo que se escribe va a la orden. Sirve para dar la salida de una orden a un programa que espera un fichero:

```consola
$ diff <(printf 'a\nb\n') <(printf 'a\nc\n')
2c2
< b
---
> c
$ echo <(true)
/dev/fd/63
```

## División en palabras

Lo que sale de una variable, de una sustitución o de la aritmética sin comillas se parte en palabras por los caracteres de `IFS` (espacio, tabulador y salto de línea por defecto). Lo que va entre comillas dobles no se parte. Ver [Comillas](comillas.md#comillas-y-palabras).

## Rutas

Una palabra con `*`, `?` o `[` sin comillas es un patrón, y se cambia por los nombres de fichero que coinciden, ordenados. Si no coincide ninguno, se queda como está.

| Patrón | Coincide con |
| --- | --- |
| `*` | Cualquier texto, también vacío |
| `?` | Un carácter |
| `[abc]`, `[a-z]` | Uno de esos caracteres, o del rango |
| `[!abc]`, `[^abc]` | Cualquier carácter menos esos |
| `[[:digit:]]`, `[[:alpha:]]`... | Una clase de caracteres |
| `\*` | El carácter `*` tal cual |

Con `shopt -s extglob` hay además `?(p)`, `*(p)`, `+(p)`, `@(p)` y `!(p)`: el patrón `p` (o `p1|p2`) cero o una vez, cualquier número de veces, una o más, exactamente una, o cualquier cosa menos `p`. Con `shopt -s globstar`, `**` entra en todos los subdirectorios.

```consola
$ touch a.c b.c c.h datos1 datos2 datos10 .oculto
$ echo *.c datos? datos[0-9]* [!a-c]*
a.c b.c datos1 datos2 datos1 datos10 datos2 datos1 datos10 datos2
$ 42sh -O extglob -c 'echo !(*.c|datos*)'
c.h
$ echo *.nada
*.nada
```

Los ficheros que empiezan por `.` solo coinciden si el patrón empieza por `.`, salvo con `shopt -s dotglob`. Otras opciones: `nullglob` (sin coincidencias, la palabra desaparece), `failglob` (es un error), `nocaseglob` (sin distinguir mayúsculas) y la variable `GLOBIGNORE` (patrones de nombres que no se dan nunca).
