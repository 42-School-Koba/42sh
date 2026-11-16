# El prompt

En modo interactivo, 42sh escribe un prompt antes de leer cada orden. Viene en colores: `[usuario]-42sh> `, con el nombre del usuario (`\u`). Se cambia con la variable `PS1`, normalmente en `~/.42shrc`.

| Variable | Cuándo sale |
| --- | --- |
| `PS1` | Antes de cada orden |
| `PS2` | En las líneas que continúan una orden sin terminar (por defecto `> `) |
| `PS3` | En el menú de `select` (por defecto `#? `) |
| `PS4` | Delante de cada línea de `set -x` (por defecto `+ `) |
| `PS0` | Después de leer la orden y antes de ejecutarla |
| `PROMPT_COMMAND` | No es un prompt: una orden, o un array de órdenes, que se ejecuta antes de escribir `PS1` |

## Secuencias

Las secuencias con barra se sustituyen al escribir el prompt. Son las de bash:

| Secuencia | Qué da |
| --- | --- |
| `\u`, `\h`, `\H` | El usuario, la máquina hasta el primer punto, la máquina entera |
| `\w`, `\W` | El directorio actual (con `~` para `HOME`), solo su último componente |
| `\$` | `#` si es root, `$` si no |
| `\s`, `\v`, `\V` | El nombre del shell, la versión, la versión con el número de revisión |
| `\d`, `\t`, `\T`, `\@`, `\A` | La fecha, la hora en 24 h, en 12 h, en 12 h con AM/PM, en 24 h sin segundos |
| `\D{formato}` | La fecha con un formato de `strftime` |
| `\j` | El número de trabajos |
| `\!`, `\#` | El número de la orden en el historial, el número de la orden en esta sesión |
| `\l` | El nombre del terminal |
| `\n`, `\e`, `\a`, `\\` | Salto de línea, escape, campana, barra |
| `\nnn` | El carácter con ese código octal |
| `\[` y `\]` | Encierran lo que no ocupa sitio en pantalla, como los colores |

`PROMPT_DIRTRIM=N` deja en `\w` y `\W` solo los últimos `N` directorios, con `...` delante.

Después de las secuencias, si la opción `promptvars` está activa (lo está por defecto), el prompt pasa por las expansiones, como si estuviera entre comillas dobles: `$PWD`, `$(orden)` y `$((...))` también valen. La expansión `${x@P}` hace lo mismo con cualquier texto, así que se puede ver cómo queda un prompt sin cambiarlo:

```consola
$ p='\s \v \$ '; echo "${p@P}"
42sh 1.0 $ 
$ cd; p='[\w] $((2 + 3)) $(echo hola)'; echo "${p@P}"
[~] 5 hola
```

## Colores

Los colores se escriben con secuencias de escape ANSI, encerradas entre `\[` y `\]` para que el editor sepa que no ocupan sitio:

```text
PS1='\[\e[1;32m\]\u\[\e[0m\]:\[\e[1;34m\]\w\[\e[0m\]\$ '
```

Sin `\[` y `\]`, el editor contaría los caracteres de la secuencia como si se vieran y el cursor quedaría desplazado al editar líneas largas.
