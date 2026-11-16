# El enunciado punto por punto

Cada requisito del enunciado de 42sh (versión 5.0), con dónde está en 42sh y en este manual.

## Instrucciones generales

| Requisito | En 42sh |
| --- | --- |
| El ejecutable se llama `42sh` | `make` genera `./42sh` |
| Makefile con las reglas habituales, que solo recompila lo necesario | `all`, `clean`, `fclean`, `re`, con dependencias de las cabeceras |
| Ningún cierre inesperado (segfault, bus error, double free) | Ver [Memoria y descriptores](memoria.md) y [Pruebas](pruebas.md) |
| El terminal no muestra basura | El modo del terminal se guarda y se restaura en cada trabajo; ver [Trabajos y señales](senales.md) |
| Sin fugas de memoria | `make test_valgrind`, con los bloques alcanzables también |
| libc, readline y termcap/ncurses permitidos | Solo la libc: el editor y el lector de terminfo son propios |

## Parte obligatoria

| Requisito | En 42sh |
| --- | --- |
| Prompt | [El prompt](prompt.md) |
| Órdenes con argumentos y búsqueda en el `PATH` | [Búsqueda de órdenes](busqueda.md) |
| Espacios y tabuladores | Separan palabras en cualquier cantidad; ver [Comillas](comillas.md) |
| Edición completa de la línea | [El editor de línea](editor.md) |
| `>`, `>>`, `<`, `<<`, `>&`, `<&` | [Redirecciones](redirecciones.md), con todas las de bash |
| `|` y `;` | [Órdenes y pipelines](ordenes.md) |
| `cd`, `echo`, `exit`, `type` | [Builtins](builtins.md), con sus opciones POSIX y las de bash |
| `&&` y `||`, con la precedencia correcta | [Órdenes y pipelines](ordenes.md#listas) y [El orden importa](redirecciones.md#el-orden-importa) |
| Variables internas: `nombre=valor` | [Variables y arrays](parametros.md) |
| `export` | [Variables y arrays](parametros.md) |
| `set` lista las variables | [Builtins](builtins.md#set) |
| `unset` | [Builtins](builtins.md#unset) |
| Variables para una sola orden (`HOME=/tmp cd`) | [Órdenes simples](ordenes.md#ordenes-simples) |
| `${}` simple y `${?}` | [Expansiones](expansiones.md#parametros) |
| `jobs`, `fg`, `bg` y `&` | [Trabajos](trabajos.md) |
| Todas las señales bien llevadas | [Trabajos y señales](senales.md) |
| Las opciones POSIX de cada builtin | [Builtins](builtins.md): todos tienen las de bash, que incluyen las de POSIX |

`env` es un programa, no un builtin, y `setenv` y `unsetenv` son de la familia csh: 42sh no los tiene, como pide el enunciado.

## Parte modular

El enunciado pide al menos 6 de estos módulos. 42sh tiene los once.

| Módulo | En 42sh |
| --- | --- |
| Inhibidores `"`, `'` y `\` | [Comillas](comillas.md), también `$'...'` y `$"..."` |
| Patrones: `*`, `?`, `[]`, `!` y rangos con `\` | [Expansiones](expansiones.md#rutas), con extglob y globstar |
| Tilde y `${x:-}`, `${x:=}`, `${x:?}`, `${x:+}`, `${#x}`, `${x%}`, `${x%%}`, `${x#}`, `${x##}` | [Expansiones](expansiones.md#parametros), con todos los demás operadores de bash |
| Grupos y subshells: `()`, `{}` | [Órdenes y pipelines](ordenes.md#grupos-y-subshells) |
| Sustitución de órdenes `$()` | [Expansiones](expansiones.md#sustitucion-de-ordenes) |
| Aritmética `$(())` con `++ -- + - * / % <= >= < > == != && ||` | [Expansiones](expansiones.md#aritmetica), con todos los operadores de C |
| Sustitución de procesos `<()` y `>()` | [Expansiones](expansiones.md#sustitucion-de-procesos) |
| Historial: `!!`, `!palabra`, `!número`, `!-número`, fichero entre sesiones, `fc` con todas las opciones POSIX, búsqueda con ++ctrl+r++ | [Historial](historial.md), con toda la expansión de readline |
| Autocompletado contextual de órdenes, builtins, ficheros y variables | [Autocompletado](autocompletado.md) |
| Modos vi y readline, elegidos con `set -o` | [El editor de línea](editor.md): todas las teclas pedidas y más |
| `alias` y `unalias` | [Alias](alias.md) |
| Tabla hash y `hash` | [Búsqueda de órdenes](busqueda.md#la-tabla-hash) |
| `test` con `-b -c -d -e -f -g -L -p -r -S -s -u -w -x -z = != -eq -ne -ge -lt -le !` y un solo operando | [Control del flujo](control.md#condiciones), con todos los de bash |

Las teclas de vi que pide el enunciado (`#`, `v`, `j`, `k`, `l`, `h`, `w`, `W`, `e`, `E`, `b`, `B`, `^`, `$`, `0`, `|`, `f`, `F`, `;`, `,`, `a`, `A`, `i`, `I`, `r`, `R`, `c`, `C`, `S`, `x`, `X`, `d`, `D`, `y`, `Y`, `p`, `P`, `u`, `U`) y las de readline (++ctrl+b++, ++ctrl+f++, ++ctrl+p++, ++ctrl+n++, ++ctrl+underscore++, ++ctrl+t++, ++alt+t++) están todas en [El editor de línea](editor.md).

## Bonus

| Bonus | En 42sh |
| --- | --- |
| Scripts: `while`, `for`, `if`, `case`, funciones... | [Control del flujo](control.md), [Funciones](funciones.md) y [Scripts](scripts.md) |
| Autocompletado de los parámetros de órdenes y builtins | [Autocompletado según la orden](autocompletado.md#segun-la-orden) y `complete` |
| Una shell que cumple el estándar POSIX | El modo POSIX (`--posix`, `set -o posix`), sobre la compatibilidad con bash |

Para que cuenten los bonus, el código tiene que estar limpio: pocos ternarios, nombres de funciones y variables explícitos, `const` donde aporta, un historial de git con mensajes claros y tests automáticos. Ver [Mapa del código](mapa.md#estilo) y [Pruebas](pruebas.md).
