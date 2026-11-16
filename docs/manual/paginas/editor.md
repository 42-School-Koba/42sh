# El editor de línea

En modo interactivo, la línea se escribe con el editor propio de 42sh. Tiene dos modos, como bash: **emacs**, el de por defecto, y **vi**. Se cambia con `set -o emacs` y `set -o vi`, también en `~/.42shrc`.

Una línea puede ocupar varias filas de la pantalla y tener caracteres de cualquier idioma, incluidos los anchos (漢字) y los emojis. Al cambiar el tamaño de la ventana, la línea se vuelve a pintar entera. Lo que se pega entra completo, con sus saltos de línea, y no se ejecuta hasta pulsar ++enter++.

## Modo emacs

### Moverse

| Teclas | Qué hace |
| --- | --- |
| ++ctrl+a++ o ++home++ | Al principio de la línea |
| ++ctrl+e++ o ++end++ | Al final de la línea |
| ++ctrl+b++ o ++arrow-left++ | Un carácter a la izquierda |
| ++ctrl+f++ o ++arrow-right++ | Un carácter a la derecha |
| ++alt+b++ o ++ctrl+arrow-left++ | Una palabra a la izquierda |
| ++alt+f++ o ++ctrl+arrow-right++ | Una palabra a la derecha |

### Borrar y cortar

| Teclas | Qué hace |
| --- | --- |
| ++backspace++ / ++del++ | Borra el carácter de la izquierda / el del cursor |
| ++ctrl+k++ | Corta hasta el final de la línea |
| ++ctrl+u++ | Corta hasta el principio de la línea |
| ++ctrl+w++ | Corta la palabra anterior, hasta el espacio |
| ++alt+backspace++ / ++alt+d++ | Corta la palabra anterior / la siguiente |

### Pegar y copiar

| Teclas | Qué hace |
| --- | --- |
| ++ctrl+y++ | Pega lo último cortado |
| ++alt+y++ | Justo después de pegar, lo cambia por lo cortado antes |
| ++ctrl+space++ | Pone la marca |
| ++alt+w++ | Copia de la marca al cursor, o la línea entera si no hay marca |
| ++ctrl+x++ ++ctrl+x++ | Intercambia el cursor y la marca |

### Editar

| Teclas | Qué hace |
| --- | --- |
| ++ctrl+t++ / ++alt+t++ | Intercambia los dos caracteres / las dos palabras del cursor |
| ++ctrl+underscore++ o ++ctrl+x++ ++ctrl+u++ | Deshace el último cambio |
| ++ctrl+v++ | Inserta la tecla siguiente tal cual (++ctrl+v++ ++tab++ da un tabulador) |
| ++ctrl+l++ | Limpia la pantalla |

### Historial y otras

| Teclas | Qué hace |
| --- | --- |
| ++arrow-up++ o ++ctrl+p++ | Orden anterior |
| ++arrow-down++ o ++ctrl+n++ | Orden siguiente |
| ++ctrl+r++ | Busca en el historial mientras se escribe (ver [Historial](historial.md#buscar)) |
| ++tab++ | Completa órdenes, rutas, variables y opciones de los builtins |
| ++ctrl+c++ | Descarta la línea |
| ++ctrl+d++ | Borra el carácter del cursor; en una línea vacía, sale del shell |
| ++enter++ o ++ctrl+j++ | Ejecuta la línea |

## Modo vi

Se empieza escribiendo, en modo inserción. ++esc++ pasa al modo comando, donde cada tecla es una orden. Un número delante repite la orden: `3w` avanza tres palabras y `2dw` borra dos.

### Volver a escribir

| Teclas | Qué hace |
| --- | --- |
| `i` / `a` | Inserta antes / después del cursor |
| `I` / `A` | Inserta al principio / al final de la línea |
| `r` + carácter | Sustituye el carácter del cursor |
| `R` | Sustituye carácter a carácter hasta pulsar ++esc++ |

### Moverse

| Teclas | Qué hace |
| --- | --- |
| `h` / `l` | Un carácter a la izquierda / a la derecha |
| `w` `b` `e` | Principio de la palabra siguiente / anterior, final de la palabra |
| `W` `B` `E` | Lo mismo, con palabras separadas solo por espacios |
| `0` / `^` / `$` | Principio, primer carácter que no es un espacio, final |
| `5|` | A la columna 5 |
| `f` `F` `t` `T` + carácter | Hasta ese carácter, hacia delante o hacia atrás |
| `;` / `,` | Repite la última búsqueda de `f` `F` `t` `T`, en el mismo sentido / al revés |
| `k` / `j`, `-` / `+` | Orden anterior / siguiente del historial |

### Cambiar, borrar y copiar

| Teclas | Qué hace |
| --- | --- |
| `x` / `X` | Borra el carácter del cursor / el de la izquierda |
| `d` + movimiento | Borra hasta donde llega el movimiento: `dw`, `d$`; `dd` borra la línea |
| `c` + movimiento | Igual, y vuelve a modo inserción: `cw`, `cc` |
| `D` / `C` | Borra hasta el final; `C` además vuelve a modo inserción |
| `s` / `S` | Sustituye el carácter / la línea entera |
| `y` + movimiento | Copia: `yw`, `yy`; `Y` copia hasta el final |
| `p` / `P` | Pega después / antes del cursor |
| `u` / `U` | Deshace el último cambio / todos los de la línea |
| `~` | Cambia mayúsculas por minúsculas y al revés, y avanza |
| `_` | Inserta la última palabra de la orden anterior y pasa a modo inserción |

### Otras

| Teclas | Qué hace |
| --- | --- |
| `#` | Convierte la línea en un comentario y la guarda en el historial sin ejecutar nada |
| `v` | Abre la línea en el editor de `$VISUAL` o `$EDITOR`; al salir, se ejecuta |

En el modo inserción valen las teclas básicas de emacs: las flechas, ++backspace++, ++tab++, ++ctrl+w++, ++ctrl+u++ y ++ctrl+v++.

## Modo tonto

Si el terminal no sabe mover el cursor (`TERM=dumb`, o sin las capacidades necesarias en terminfo), el editor pasa a un modo sencillo: se escribe y se borra al final de la línea, sin moverse por ella. Con `--noediting`, o dentro de `M-x shell` de emacs, no hay editor: las líneas se leen tal cual.

## Opciones del editor

Además de `emacs` y `vi`, el editor tiene tres opciones propias en `set -o`, que bash no tiene:

| Opción | Qué hace |
| --- | --- |
| `hide_ctrl_chars` | No escribir `^C` al cortar una línea con ++ctrl+c++ |
| `multiwidth_chars` | Calcular el ancho de los caracteres anchos y combinados (activada por defecto) |
| `system_clipboard` | Mandar lo cortado y lo copiado al portapapeles del sistema, con la secuencia OSC 52 que entienden xterm, Windows Terminal, kitty y tmux |

Las teclas no se pueden cambiar: no hay `bind` ni `~/.inputrc` (ver [Ausencias](mejoras.md#ausencias)).
