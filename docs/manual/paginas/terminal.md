# El terminal

El editor de línea (`src/terminal/readinput/`) es propio. No usa readline ni termcap: el enunciado los permite, pero un editor propio deja controlar cada tecla y cada escritura, y no arrastra memoria que valgrind vea al salir.

## Leer el terminal

`terminfo.c` lee la base de datos terminfo del sistema (`/usr/share/terminfo`, `~/.terminfo`, `TERMINFO` y `TERMINFO_DIRS`) en sus dos formatos y saca las capacidades que hacen falta: mover el cursor, borrar, las secuencias de las teclas. Si al terminal le faltan, el editor pasa al modo tonto.

Al empezar a leer, el terminal pasa a modo crudo (sin eco, tecla a tecla) y al acabar vuelve al modo de antes, también si el shell sale por una señal.

## De la tecla a la acción

`keys.c` junta los bytes en teclas: un carácter UTF-8 entero, o una secuencia de escape como `ESC [ 1 ; 5 D` (++ctrl+arrow-left++). Reconoce las secuencias de todos los terminales conocidos para ++home++, ++end++ y las flechas, además de las de terminfo. Un ++esc++ suelto se distingue del principio de una secuencia esperando un momento al byte siguiente. Lo pegado llega entre las marcas de pegado entre corchetes (*bracketed paste*) y entra entero, sin ejecutarse.

Cada modo (`modes/readline.c`, `modes/vi.c` y `modes/dumb.c`) traduce las teclas en acciones sobre el búfer de la línea. El anillo de cortes (`killring.c`), el deshacer (`undo.c`), el historial y la búsqueda son comunes a los tres.

## Pintar

`display.c` pinta la línea. Calcula el ancho de cada carácter (los anchos ocupan dos columnas, los combinados ninguna) y en qué fila y columna queda cada uno, para mover el cursor por una línea que ocupa varias filas. Para no parpadear, solo vuelve a escribir lo que ha cambiado, y cada tecla produce como mucho una escritura al terminal.

Al cambiar el tamaño de la ventana, espera a que pasen 100 ms sin otro cambio y repinta una sola vez. Antes pregunta al terminal dónde está el cursor (`ESC [ 6n`) para saber si el terminal ha recolocado el texto con el ancho nuevo, y así no deja restos ni prompts repetidos.

## Autocompletado

`completion/` decide qué se completa con el propio lexer: lo que hay antes del cursor se analiza como una orden, así que se sabe si la palabra es el nombre de la orden, un argumento, el destino de una redirección o algo dentro de `$(`. `candidates.c` reúne las opciones (órdenes, ficheros, variables, usuarios, máquinas) y `programmable.c` aplica las especificaciones de `complete`.

## Pruebas

`tests/editor/` abre 42sh en un pseudo-terminal, le manda teclas y lee la pantalla con el emulador pyte: cada test comprueba lo que se ve, no lo que se escribe. Hay casos para cada tecla de los dos modos, el historial, la búsqueda, el pegado, los caracteres anchos y el cambio de tamaño (con un emulador que recoloca el texto como Windows Terminal). Un fuzzer manda teclas al azar a `42sh-asan`.
