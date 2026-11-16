# Mapa del código

42sh son unas 59 000 líneas de C en 150 ficheros, sin bibliotecas externas. La carpeta `inc/` repite la estructura de `src/` con las cabeceras.

| Carpeta | Ficheros | Líneas | Qué hay |
| --- | ---: | ---: | --- |
| `src/parser/lexer/` | 9 | 3 300 | El lexer: palabras con sus segmentos, operadores, alias, palabras reservadas, heredocs |
| `src/parser/parser/` | 7 | 2 700 | El parser descendente recursivo y el árbol de la orden (`inc/parser/ast.h`) |
| `src/expansion/` | 10 | 6 300 | Las expansiones, la aritmética, los patrones y la expansión de rutas |
| `src/executor/` | 19 | 8 100 | La ejecución de cada nodo, las redirecciones, los procesos, los trabajos y las funciones |
| `src/builtins/` | 56 | 12 300 | Un fichero por builtin, en `special/`, `regular/` y `42sh/` (los que POSIX no pide) |
| `src/internal/` | 19 | 7 100 | El estado del shell: variables, opciones, alias, tabla hash, trampas, arranque, memoria |
| `src/terminal/readinput/` | 19 | 11 400 | El editor de línea: modos, pintado, historial, búsqueda, autocompletado, terminfo |
| `src/terminal/` | 2 | 1 400 | La lectura de las órdenes (`input.c`) y las señales (`signal.c`) |
| `src/utils/` | 8 | 2 400 | Funciones de apoyo `ft_*` |

## Dónde empieza cada cosa

| Para entender... | Mirar |
| --- | --- |
| El arranque | `src/main.c` y `src/internal/startup.c` |
| Cómo se lee una orden | `src/terminal/input.c`: `run_string`, `run_file` e `interactive_input` |
| Cómo se trocea | `src/parser/lexer/`, con `SH42_DEBUG_TOKENS=1` |
| El árbol | `inc/parser/ast.h` y `src/parser/parser/`, con `SH42_DEBUG_AST=1` |
| Las expansiones | `src/expansion/expand.c`, el motor, y sus contextos |
| La ejecución | `execute` en `src/executor/execute.c`, que reparte por tipo de nodo |
| Un builtin | `src/builtins/*/nombre.c` |
| Las teclas del editor | `src/terminal/readinput/modes/readline.c` y `vi.c` |

## El estado global

Todo el estado del shell está en dos estructuras: `shell` (`inc/internal/shell.h`), con las variables, las opciones, los trabajos, el código de salida y el modo; y `terminal` (`inc/terminal/terminal.h`), con lo que el editor necesita del terminal.

## Estilo

El código está en bloques `#pragma region` con un nombre, que el editor puede plegar, con tabuladores y las llaves en la misma línea. Los tipos se llaman `t_nombre` (y `s_nombre`, `e_nombre` para las estructuras y las enumeraciones) y las funciones y variables, en *snake_case* con nombres explícitos. Los comentarios, en español, dicen por qué se hace algo y, cuando sigue a bash, qué función de bash imita.
