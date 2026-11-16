# Historial

En modo interactivo, cada orden se guarda en el historial. Las flechas ++arrow-up++ y ++arrow-down++ (o `k` y `j` en el modo comando de vi) recorren las órdenes anteriores, y al salir el historial se guarda en `~/.42sh_history` para la sesión siguiente.

Una orden de varias líneas, como un bucle, es una sola entrada, y vuelve entera.

## Buscar

++ctrl+r++ busca hacia atrás mientras se escribe: cada carácter afina la búsqueda y la línea que coincide se ve con lo buscado resaltado.

| Teclas | Qué hace |
| --- | --- |
| ++ctrl+r++ / ++ctrl+s++ | La coincidencia anterior / la siguiente |
| ++enter++ | Ejecuta la línea encontrada |
| ++arrow-right++, ++ctrl+e++ y otras teclas de movimiento | Deja la línea para editarla |
| ++ctrl+g++ o ++esc++ | Cancela y vuelve a la línea de antes |

## Expansión con `!`

Una palabra que empieza por `!` se sustituye por una orden anterior antes de ejecutar la línea, y la línea expandida se escribe para que se vea qué se ejecuta. Es la expansión de readline, completa:

| Escrito | Qué da |
| --- | --- |
| `!!` | La orden anterior |
| `!n`, `!-n` | La orden número `n`, la de `n` órdenes atrás |
| `!texto`, `!?texto?` | La última que empieza por `texto`, la última que lo contiene |
| `!#` | Lo escrito hasta ahora en esta línea |
| `^viejo^nuevo` | La orden anterior, cambiando `viejo` por `nuevo` |

Detrás del evento puede ir una palabra (`!!:2`, `!$` la última, `!^` la primera, `!*` todas menos la orden, `!:2-4` un rango) y modificadores: `:h` quita el último componente de una ruta, `:t` deja solo el último, `:r` quita la extensión, `:e` deja solo la extensión, `:s/a/b/` sustituye (`:gs` todas las veces), `:p` escribe sin ejecutar, `:q` entrecomilla.

```consola
$ HISTCONTROL=ignorespace
$ echo uno dos /tmp/informe.txt
uno dos /tmp/informe.txt
$ echo !$:t !$:r !!:1
echo informe.txt /tmp/informe uno
informe.txt /tmp/informe uno
$ ^uno^UNO
echo informe.txt /tmp/informe UNO
informe.txt /tmp/informe UNO
$  history -p '!-3:s/uno/UNO/'
echo UNO dos /tmp/informe.txt
```

La expansión no se hace entre comillas simples ni en los scripts, salvo con `set -H`. `histchars` cambia los tres caracteres (`!^#`). Con `shopt -s histverify`, la línea expandida no se ejecuta: se deja en el prompt para revisarla.

## `history` y `fc`

```consola
$ echo a; echo b
a
b
$ history 2
    1  echo a; echo b
    2  history 2
$ fc -l -2
1	 echo a; echo b
2	 history 2
```

| Orden | Qué hace |
| --- | --- |
| `history [n]` | Lista el historial, o las últimas `n` entradas |
| `history -c`, `history -d n` | Borra todo, borra una entrada (o un rango `a-b`) |
| `history -a`, `-n`, `-r`, `-w` | Guarda lo nuevo, trae lo de otras sesiones, lee el fichero, escribe el fichero |
| `history -s texto` | Añade una entrada sin ejecutarla |
| `fc` | Abre la última orden en el editor (`FCEDIT`, `EDITOR` o `vi`) y la ejecuta al salir |
| `fc -l [a] [b]` | Lista un rango, como `history` |
| `fc -s viejo=nuevo` | Repite la última orden con una sustitución |

## Variables

| Variable | Qué hace |
| --- | --- |
| `HISTFILE` | El fichero (por defecto `~/.42sh_history`). Sin valor, no se guarda |
| `HISTSIZE`, `HISTFILESIZE` | Cuántas entradas se guardan en memoria y en el fichero (sin valor, todas) |
| `HISTCONTROL` | `ignorespace` (no guardar las que empiezan por espacio), `ignoredups` (ni las repetidas seguidas), `ignoreboth` (las dos) y `erasedups` (borrar las repetidas anteriores) |
| `HISTIGNORE` | Patrones separados por `:` de órdenes que no se guardan (`ls:cd *:&`) |
| `HISTTIMEFORMAT` | Con valor, `history` muestra la fecha de cada entrada con ese formato (`%F %T `) |

## Varias sesiones a la vez

En bash, cada sesión que sale reescribe el fichero con su lista y se pierde lo de las demás. En 42sh las sesiones no se pisan: el fichero se escribe con bloqueo y de una vez, y lo nuevo de cada sesión se mezcla con lo que ya tenga, por orden de tiempo. `history -a` guarda en el momento lo nuevo de esta sesión, y `history -n` trae lo que hayan guardado las demás.

El fichero guarda la hora y la longitud de cada orden (cada entrada es `hora␟longitud␟orden` y un salto de línea, con el carácter `\x1F` de separador), así que las de varias líneas vuelven enteras. También lee el formato de bash, con `#hora` y una orden por línea. Se escribe en un temporal del mismo directorio que después se renombra encima, así que un corte o un disco lleno dejan el fichero de antes; si `HISTFILE` es un enlace, se escribe en su destino.
