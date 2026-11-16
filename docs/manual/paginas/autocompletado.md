# Autocompletado

++tab++ completa la palabra del cursor. Lo que ofrece depende de dónde está la palabra en la orden, que el editor analiza con el mismo lexer que la ejecuta.

| Dónde | Qué completa |
| --- | --- |
| El nombre de la orden | Alias, palabras reservadas, funciones, builtins y programas del `PATH`; con `/`, rutas |
| Un argumento | Ficheros y directorios |
| Detrás de `$` o `${` | Nombres de variables, del shell y del entorno |
| Detrás de `~` | Nombres de usuario |
| Detrás de `@` | Nombres de máquina (de `HOSTFILE` o `/etc/hosts`) |
| Una palabra con comodines | La lista de lo que coincide (`*.c` + ++tab++) |
| Dentro de `$(`, `<(` o `` ` `` | Lo mismo, como si fuera una orden nueva |

En `ls /us` + ++tab++ solo se ofrece el contenido de `/` que empieza por `us`, y en `echo ${HO` + ++tab++ solo las variables que empiezan por `HO`, como pide el enunciado.

## Una, varias o ninguna

- **Una opción**: se completa entera, con una `/` detrás si es un directorio o un espacio si es otra cosa. Los caracteres especiales (espacios, comillas, `$`...) se escapan.
- **Varias**: se completa lo que tienen en común. Si no hay nada en común, o al pulsar ++tab++ otra vez, se listan debajo de la línea, en columnas. Si son más de las que caben (`Display all 312 possibilities? (y or n)`), se pregunta antes.
- **Ninguna**: no pasa nada.

Los ficheros que empiezan por `.` solo se ofrecen si la palabra empieza por `.`.

## Un PATH grande o lento

Con la línea vacía, ++tab++ busca todas las órdenes de todos los directorios del `PATH`. En un `PATH` lento, como el de WSL con las carpetas de Windows (`/mnt/c/...`), eso puede tardar unos segundos. Para que el editor no se quede sin responder:

- **Si llega una tecla mientras busca**, la búsqueda se abandona sin completar nada y la tecla se atiende al momento. Solo se abandona una búsqueda que ya lleva un cuarto de segundo: lo escrito deprisa justo detrás de ++tab++ (`cd Doc` + ++tab++ + `/`) se completa como siempre.
- **Lo leído de cada directorio se guarda**, así que el siguiente ++tab++ es inmediato. Lo guardado vale mientras no cambie la fecha de modificación del directorio, que cambia al crear, borrar o renombrar un fichero. Con un prefijo (`ex` + ++tab++), cada opción se vuelve a comprobar. Con la línea vacía no se vuelve a comprobar si cada fichero sigue siendo ejecutable, así que un programa al que se le acaba de quitar el permiso de ejecución todavía puede salir en esa lista.

bash no guarda nada ni abandona la búsqueda: con el mismo `PATH` tarda más y no escribe nada hasta acabar. Con bash-completion instalado no se nota, porque con la línea vacía completa ficheros del directorio actual en vez de órdenes.

## Según la orden

Algunos builtins completan lo que esperan, sin configurar nada:

| Orden | Qué completa |
| --- | --- |
| `cd`, `pushd` | Solo directorios |
| `unset`, `export`, `readonly`, `declare`, `typeset`, `local` | Nombres de variables |
| `alias`, `unalias` | Alias |
| `help`, `enable`, `builtin` | Builtins |
| `type`, `command`, `hash` | Órdenes |
| `shopt`, `set -o` | Sus opciones |
| Un `-` en cualquier builtin | Las opciones de ese builtin |

Para el resto está el autocompletado programable de bash: `complete` dice qué completar para una orden, `compgen` genera las opciones y `compopt` cambia cómo se completan. Las funciones de completado reciben `COMP_WORDS`, `COMP_CWORD`, `COMP_LINE` y `COMP_POINT`, y devuelven las opciones en `COMPREPLY`.

```consola
$ complete -W 'start stop status' servicio
$ compgen -W 'start stop status' -- st
start
stop
status
$ compgen -W 'start stop status' -- sta
start
status
$ complete -p servicio
complete -W 'start stop status' servicio
```

Con esa especificación, `servicio sta` + ++tab++ ofrece `start` y `status`.

## Opciones

| Opción de `shopt` | Qué cambia |
| --- | --- |
| `progcomp` | Usa las especificaciones de `complete` (activada) |
| `progcomp_alias` | Si la orden es un alias, usa la especificación de lo que hay dentro |
| `hostcomplete` | Completa nombres de máquina detrás de `@` (activada) |
| `no_empty_cmd_completion` | En una línea vacía, ++tab++ no lista todas las órdenes |
| `direxpand`, `dirspell` | Expande las variables de las rutas; corrige errores en los nombres de directorio |
| `force_fignore` | Los sufijos de `FIGNORE` no se ofrecen aunque sea lo único que hay (activada) |
