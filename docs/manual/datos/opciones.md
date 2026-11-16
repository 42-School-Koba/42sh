# Opciones

42sh tiene las opciones de bash 5.2, con su nombre, su orden y su valor por defecto, más tres propias del editor. Las de `set` se activan con `set -o nombre` (o la letra, `set -e`) y se desactivan con `set +o nombre`; las de `shopt`, con `shopt -s nombre` y `shopt -u nombre`. Las dos se pueden dar al arrancar (`42sh -o nombre`, `42sh -O nombre`). El valor por defecto de cada una sale del propio 42sh.

`SHELLOPTS` y `BASHOPTS` guardan la lista de las activas; si están exportadas, un 42sh hijo arranca con ellas.

## Opciones de `set`

### allexport
`-a`. Toda variable que se crea o se cambia se exporta.

### braceexpand
`-B`. Expansión de llaves (`{a,b}`, `{1..5}`).

### emacs
El editor de línea en modo emacs. Ver [El editor de línea](editor.md).

### errexit
`-e`. El shell sale en cuanto una orden falla, salvo en las condiciones de `if`, `while` y `until`, a la izquierda de `&&` y `||` y detrás de `!`.

### errtrace
`-E`. Las funciones, las sustituciones y los subshells heredan la trampa `ERR`.

### functrace
`-T`. Las funciones, las sustituciones y los subshells heredan las trampas `DEBUG` y `RETURN`.

### hashall
`-h`. Guarda las rutas de los programas en la tabla hash.

### histexpand
`-H`. Expansión del historial con `!`.

### history
Guarda las órdenes en el historial.

### ignoreeof
++ctrl+d++ no sale del shell: hay que escribir `exit`. Avisa 10 veces, o las que diga `IGNOREEOF`.

### interactive-comments
Lo mismo que la opción `interactive_comments` de `shopt`.

### keyword
`-k`. Las asignaciones valen para la orden estén donde estén, no solo delante.

### monitor
`-m`. Control de trabajos: cada trabajo en su grupo de procesos, avisos y ++ctrl+z++.

### noclobber
`-C`. `>` no sobrescribe un fichero que ya existe; `>|` sí.

### noexec
`-n`. Lee las órdenes sin ejecutarlas, para comprobar la sintaxis de un script. No vale en modo interactivo.

### noglob
`-f`. Sin expansión de rutas: `*` es un carácter normal.

### nolog
**Sin efecto.** bash también la acepta y la ignora.

### notify
`-b`. Avisa en el momento de los trabajos que terminan, no antes del siguiente prompt.

### nounset
`-u`. Usar una variable sin valor es un error.

### onecmd
`-t`. Sale después de leer y ejecutar una orden.

### physical
`-P`. `cd` y `pwd` usan el camino físico, sin enlaces simbólicos.

### pipefail
El código de un pipeline es el de la última orden que ha fallado, o 0 si no ha fallado ninguna.

### posix
Modo POSIX: los cambios de bash para seguir el estándar (los builtins especiales, `ENV`, los mensajes...). Activa también `interactive_comments`, `sourcepath`, `expand_aliases`, `inherit_errexit` y `shift_verbose`. Asignar `POSIXLY_CORRECT` lo activa.

### privileged
`-p`. No importa las funciones del entorno, ni `SHELLOPTS`, `BASHOPTS`, `CDPATH` y `GLOBIGNORE`; `set +p` pasa al usuario real.

### verbose
`-v`. Escribe cada línea tal como se lee.

### vi
El editor de línea en modo vi. Ver [El editor de línea](editor.md).

### xtrace
`-x`. Escribe cada orden, ya expandida, antes de ejecutarla, con `PS4` delante. `BASH_XTRACEFD` dice a qué descriptor.

### hide_ctrl_chars
**Propia de 42sh.** No escribe `^C` al cortar la línea con ++ctrl+c++.

### multiwidth_chars
**Propia de 42sh.** Calcula el ancho en pantalla de los caracteres anchos y combinados.

### system_clipboard
**Propia de 42sh.** Lo cortado y lo copiado en el editor va también al portapapeles del sistema (secuencia OSC 52).

Las tres opciones propias no salen en `SHELLOPTS`, porque un bash que la heredara las rechazaría. Las opciones de una letra que solo valen al arrancar (`-c`, `-i`, `-l`, `-r`, `-s`, `-D`) están en [Arrancar](arrancar.md#opciones).

## Opciones de `shopt`

### autocd
Escribir el nombre de un directorio como orden entra en él.

### assoc_expand_once
Los índices de los arrays asociativos se expanden una sola vez en las asignaciones y en `unset`.

### cdable_vars
Si `cd` no encuentra el directorio, prueba con el valor de la variable de ese nombre.

### cdspell
`cd` corrige un error de una letra (una de más, de menos o cambiada) en cada componente.

### checkhash
Antes de ejecutar una ruta guardada en la tabla hash, comprueba que sigue existiendo.

### checkjobs
Al salir, avisa también de los trabajos que siguen corriendo, no solo de los detenidos.

### checkwinsize
Pone al día `LINES` y `COLUMNS` después de cada orden.

### cmdhist
Una orden de varias líneas es una sola entrada del historial.

### compat31
**Sin efecto**, como `compat32`, `compat40`, `compat41`, `compat42`, `compat43` y `compat44`: en bash imitan versiones antiguas de bash, y la referencia de 42sh es bash 5.2. Se aceptan porque rechazarlas rompería los scripts que las ponen, y se reflejan entre ellas y con `BASH_COMPAT` como en bash (activar una pone el nivel, y un nivel fuera de rango avisa).

### compat32
**Sin efecto.** Ver `compat31`.

### compat40
**Sin efecto.** Ver `compat31`.

### compat41
**Sin efecto.** Ver `compat31`.

### compat42
**Sin efecto.** Ver `compat31`.

### compat43
**Sin efecto.** Ver `compat31`.

### compat44
**Sin efecto.** Ver `compat31`.

### complete_fullquote
**Sin efecto**, como en bash 5.2, que la vuelve a activar en cada autocompletado. El entrecomillado de los nombres completados es siempre el de bash con ella activada.

### direxpand
Al completar, sustituye las variables de una ruta por su valor en la línea.

### dirspell
Al completar, corrige los errores en los nombres de directorio.

### dotglob
Los patrones también coinciden con los ficheros que empiezan por `.`.

### execfail
Un `exec` que falla no termina un script.

### expand_aliases
Expande los alias. Activada en modo interactivo.

### extdebug
Modo de depuración: `declare -F` da la línea y el fichero de las funciones, una trampa `DEBUG` que no devuelve 0 salta la orden, y `BASH_ARGV` y `BASH_ARGC` se rellenan.

### extglob
Los patrones de extglob: `?(p)`, `*(p)`, `+(p)`, `@(p)` y `!(p)`.

### extquote
`$'...'` y `$"..."` se entienden dentro de `${...}` entre comillas dobles.

### failglob
Un patrón que no coincide con nada es un error.

### force_fignore
Los sufijos de `FIGNORE` no se ofrecen al completar aunque sean lo único que hay.

### globasciiranges
Los rangos de los patrones (`[a-z]`) van por el orden de los códigos, no por el del idioma.

### globskipdots
Los patrones no coinciden nunca con `.` ni `..`.

### globstar
`**` en una ruta entra en todos los subdirectorios.

### gnu_errfmt
Los mensajes de error con el formato de GNU (`fichero:línea:`).

### histappend
Al salir, el historial se añade al fichero. En 42sh las sesiones se mezclan siempre; con ella, también tras `history -c` o `-d`.

### histreedit
Si una expansión del historial falla, la línea vuelve al editor para corregirla.

### histverify
La línea con una expansión del historial no se ejecuta: vuelve al editor ya expandida.

### hostcomplete
Detrás de `@`, se completan nombres de máquina.

### huponexit
Un shell de login interactivo manda `SIGHUP` a sus trabajos al salir.

### inherit_errexit
Las sustituciones de órdenes heredan `set -e`.

### interactive_comments
`#` empieza un comentario también en modo interactivo.

### lastpipe
Sin control de trabajos, la última orden de un pipeline se ejecuta en el propio shell.

### lithist
Con `cmdhist`, las órdenes de varias líneas se guardan con sus saltos de línea y no con `;`.

### localvar_inherit
Una variable local toma el valor y los atributos de la de fuera con el mismo nombre.

### localvar_unset
`unset` de una variable local de una función de más arriba la deja sin valor, en vez de mostrar la de fuera.

### login_shell
Solo de lectura: dice si el shell es de login.

### mailwarn
Avisa cuando se lee un fichero de correo que se vigila (`MAIL`, `MAILPATH`).

### no_empty_cmd_completion
En una línea vacía, ++tab++ no lista las órdenes.

### nocaseglob
Los patrones de rutas no distinguen mayúsculas.

### nocasematch
`case` y `[[ ]]` comparan sin distinguir mayúsculas.

### noexpand_translation
El texto de `$"..."` se entrecomilla como `'...'` en vez de `"..."`.

### nullglob
Un patrón que no coincide con nada desaparece, en vez de quedarse como está.

### patsub_replacement
En `${x/a/b}`, un `&` en `b` es lo que ha coincidido.

### progcomp
El autocompletado programable (`complete`).

### progcomp_alias
Si una orden sin especificación de `complete` es un alias, se usa la de lo que hay dentro.

### promptvars
Los prompts pasan por las expansiones.

### restricted_shell
Solo de lectura: dice si el shell es restringido.

### shift_verbose
`shift` avisa si se pide quitar más argumentos de los que hay.

### sourcepath
`.` y `source` buscan el fichero en el `PATH`.

### varredir_close
Los descriptores de `{var}>f` se cierran al acabar la orden.

### xpg_echo
`echo` interpreta las secuencias con `\` sin necesidad de `-e`.
