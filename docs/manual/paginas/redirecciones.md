# Redirecciones

Una redirección cambia de dónde lee o adónde escribe una orden. Cada programa empieza con tres descriptores abiertos: **0**, la entrada estándar; **1**, la salida estándar; y **2**, la salida de errores. Delante del operador puede ir el número del descriptor (`2>`); sin número, `<` es el 0 y `>` el 1.

| Forma | Qué hace |
| --- | --- |
| `< f` | Lee de `f` |
| `> f` | Escribe en `f`, vaciándolo antes (con `set -C`, si existe, falla; `>|` lo fuerza) |
| `>> f` | Escribe al final de `f` |
| `<> f` | Abre `f` para leer y escribir |
| `n>&m`, `n<&m` | El descriptor `n` pasa a ser una copia de `m` |
| `n>&-`, `n<&-` | Cierra el descriptor `n` |
| `n>&m-` | Mueve `m` a `n` y cierra `m` |
| `&> f`, `&>> f` | La salida y los errores a `f` (`>& f` también) |
| `<< FIN` | Documento en línea (*heredoc*): las líneas siguientes, hasta `FIN` |
| `<<- FIN` | Igual, quitando los tabuladores del principio de cada línea |
| `<<< palabra` | La palabra, con un salto de línea, como entrada (*herestring*) |
| `{var}> f` | Abre `f` en un descriptor libre (10 o más) y guarda su número en `var` |

```consola
$ echo uno > f; echo dos >> f; cat < f
uno
dos
$ ls noexiste 2> errores; wc -l < errores
1
$ tr a-z A-Z <<< "hola mundo"
HOLA MUNDO
```

## El orden importa

Las redirecciones se aplican de izquierda a derecha. Es lo que el enunciado pide vigilar con estas dos órdenes:

```consola
$ ls noexiste . 2>&1 >/dev/null
ls: cannot access 'noexiste': No such file or directory
$ ls noexiste . >/dev/null 2>&1
```

En la primera, `2>&1` copia el descriptor 1 cuando aún es el terminal, y después el 1 se va a `/dev/null`: los errores se siguen viendo. En la segunda, el 1 va primero a `/dev/null` y el 2 lo copia: no se ve nada.

## Documentos en línea

En un heredoc se expanden las variables, las sustituciones y la aritmética, salvo si la palabra del final lleva alguna comilla (`<< 'FIN'`): entonces el texto va tal cual.

```consola
$ nombre=Ana
$ cat << FIN
> Hola, $nombre: hoy es $(date -d @0 -u +%Y).
> FIN
Hola, Ana: hoy es 1970.
$ cat << 'FIN'
> Sin expandir: $nombre
> FIN
Sin expandir: $nombre
```

## Descriptores propios

`exec` sin orden aplica las redirecciones al propio shell, para todo lo que venga después:

```consola
$ exec 3> registro
$ echo primera >&3; echo segunda >&3
$ exec 3>&-
$ cat registro
primera
segunda
$ exec {fd}< registro; read -u $fd linea; echo "$fd: $linea"
10: primera
```

Los ficheros especiales `/dev/stdin`, `/dev/stdout`, `/dev/stderr`, `/dev/fd/N` y `/dev/tcp/máquina/puerto` funcionan como en bash, aunque el sistema no los tenga.
