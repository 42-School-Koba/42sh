# Motor de expansiones

Las expansiones están en `src/expansion/`. Se hacen justo antes de ejecutar cada orden, sobre los segmentos que dejó el lexer.

## Campos con máscara

El motor (`expand.c`) convierte una palabra en **campos**. Cada campo es un texto con una **máscara**: un byte por carácter que dice si ese carácter es literal, si salió de una expansión o si iba entre comillas. La máscara decide dos cosas:

- **La división en palabras**: solo se parte por `IFS` lo que salió de una expansión sin comillas. Se hace mientras se añade el texto, no en una pasada aparte.
- **Qué es patrón**: un `*` literal o expandido sin comillas es un comodín; uno entre comillas es un carácter. `field_pattern` escribe el patrón con `\` delante de lo literal.

Hay un contexto para cada uso, porque cada uno expande distinto: los argumentos (`expand_argv`), una cadena sin dividir (`expand_string`), una asignación (`expand_assignment`, con la tilde tras `:`), las listas de un array (`expand_compound`), el destino de una redirección (`expand_target`, que debe dar una sola palabra), un patrón (`expand_pattern`) y un heredoc (`expand_heredoc`).

## Las piezas

| Fichero | Qué hace |
| --- | --- |
| `brace.c` | Las llaves, lo primero, sobre los elementos de la palabra. Los resultados salen de uno en uno, sin generarlos todos a la vez |
| `tilde.c` | La tilde |
| `parameter.c`, `operator.c` | `${...}`: separa el nombre, el índice y el operador, saca el valor y aplica `:-`, `#`, `/`, `^^`... |
| `transform.c` | Los `@Q`, `@E`, `@P`, `@A`... |
| `arithmetic.c` | El evaluador aritmético, como el de bash: `$(( ))`, `(( ))`, `let`, los índices y `declare -i` |
| `substitution.c` | `$(...)` y `<(...)`: los hijos son trabajos internos, y los descriptores de `<(...)` se cierran al acabar la orden |
| `pattern.c` | El motor de patrones: `*`, `?`, `[...]` y extglob, sobre caracteres anchos |
| `glob.c` | La expansión de rutas, con `globstar`, las opciones de `shopt` y `GLOBIGNORE` |

Un error de expansión (`${x:?}`, una división por cero, `bad substitution`) descarta la orden, y en un script no interactivo, como en bash, según el caso termina el shell (`expansion_discard` y `expansion_fatal`). Un `${x:=v}` que no puede asignar (una variable de solo lectura) descarta con 2, como bash, salvo en el texto de `-c`, `eval`, `.` o `$( )`, que lo deja en 1 (`expansion_discard_assign`).

## Patrones sin recursión

El motor de patrones compara lo que va después del último extglob en un bucle: cuando algo no coincide, el último `*` toma un carácter más. Lo de antes baja por recursión, con una guarda de pila. Los resultados de cada extglob contra cada trozo del texto se guardan, así que `+(*|a)` no explota de forma exponencial como en bash. El mismo motor lo usan `case`, `[[ == ]]`, `${x#p}`, `HISTIGNORE`, `GLOBIGNORE` y el autocompletado.

## Aritmética

El evaluador sigue a `expr.c` de bash, con una marca de error en vez de `longjmp`. Los operadores binarios que asocian por la izquierda se leen en un bucle por precedencias, y cada punto que anida mira la pila, así que una expresión enorme da un error y no tumba el shell. Los errores tienen el mensaje de bash, con el token donde falló:

```consola
$ echo $(( 2 + * 3 ))
42sh: 2 + * 3 : syntax error: operand expected (error token is "* 3 ")
$ x=7; echo $(( x << 2 | 1 )) $(( -7 / 2 )) $(( -7 % 2 ))
29 -3 -1
```

## Pruebas

Las expansiones tienen su fuzzer (`42sh-fuzz-expand`) y una prueba diferencial de extglob, `tests/fuzz/extglob.py`, que compara con un comparador por fuerza bruta escrito aparte.
