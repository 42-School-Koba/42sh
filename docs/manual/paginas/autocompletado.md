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
