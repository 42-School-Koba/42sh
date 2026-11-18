# Rendimiento

Este capítulo compara la velocidad y la memoria de 42sh con las de bash, que es su referencia, y con las de dash, el `sh` de Debian y Ubuntu, que sirve de suelo: es un shell mínimo, sin arrays, sin `[[ ]]` y sin editor, pensado para arrancar y ejecutar scripts deprisa.

En resumen:

- **Arrancar y lanzar procesos cuesta lo mismo que en bash.** El arranque, las órdenes externas, los pipelines, las sustituciones de órdenes y los comodines van a la par, porque ahí el tiempo se va en `fork`, `execve` y el sistema de ficheros, no en el shell.
- **El trabajo interno es de 1,3 a 3 veces más lento.** Los bucles, la aritmética, las llamadas a funciones, los patrones de `case` y los arrays tardan más que en bash. 42sh está escrito para ser estable y fácil de leer, no para ser rápido: cada palabra pasa por el motor de expansiones completo, con su máscara por byte, y cada orden por las guardas de pila y la pila de limpieza.
- **Donde bash tiene costes cuadráticos, 42sh es mucho más rápido.** Concatenar cadenas en un bucle es unas 13 veces más rápido, y un reemplazo `${s//a/b}` sobre una cadena larga, cientos de veces más rápido.
- **Gasta menos memoria.** Entre un 15 y un 25 % menos que bash en casi todas las pruebas; solo un array indexado muy grande ocupa algo más.
- **Analizar un script es más lento.** El lexer y el parser guardan más información por palabra (segmentos, texto original, alias), y un script de 60000 líneas tarda 0,15 s frente a los 0,02 s de bash. En un script real no se nota.

Para un uso interactivo o para scripts normales, la diferencia no se percibe: lo que domina es el tiempo de los programas que se lanzan.

## Cómo se ha medido

Con `tests/rendimiento/run.sh`, que ejecuta cada prueba con `-c` en cada shell y toma la mediana de varias repeticiones (aquí, tres). El tiempo es el de reloj de la ejecución entera, arranque incluido; la memoria es el máximo residente que da GNU `time` (`%M`). Las pruebas que usan algo que no es POSIX (arrays, `(( ))`, `[[ ]]`, `${s//a/b}`, `globstar`) no se pasan a dash.

```
tests/rendimiento/run.sh [-n veces] [shell...]
```

| | |
|---|---|
| Máquina | AMD Ryzen 7 7800X3D, 32 GB, Linux 6.18 en WSL2 |
| 42sh | 1.0, compilado con clang 18 y `-O2` |
| bash | 5.2.21 |
| dash | 0.5.12 |

## Tiempo

En segundos. La última columna es el tiempo de 42sh dividido entre el de bash: por debajo de 1, 42sh es más rápido.

| Prueba | 42sh | bash | dash | 42sh/bash |
|---|---:|---:|---:|---:|
| Arranque (`-c true`, 200 veces) | 0,19 | 0,20 | 0,11 | 0,93 |
| Órdenes externas (`/bin/true`), 2000 | 1,15 | 1,04 | 0,80 | 1,11 |
| Pipelines (`echo x` a `cat`), 1000 | 0,99 | 0,96 | 0,81 | 1,03 |
| Sustituciones de órdenes `$( )`, 2000 | 0,78 | 0,72 | 0,44 | 1,09 |
| Comodines: 20000 ficheros, 20 veces | 0,25 | 0,24 | 0,15 | 1,07 |
| `globstar` (`**`): 22000 rutas, 10 veces | 0,36 | 0,41 | — | 0,90 |
| Bucle `while` con `[ ]` y `$(( ))`, 200000 vueltas | 0,72 | 0,37 | 0,13 | 1,95 |
| Bucle `for (( ))`, 1000000 vueltas | 2,77 | 0,94 | — | 2,94 |
| Aritmética: 300000 expresiones | 0,97 | 0,39 | — | 2,50 |
| Llamadas a funciones, 200000 | 1,32 | 0,68 | 0,18 | 1,95 |
| Patrones en `case`, 300000 | 1,61 | 0,77 | 0,24 | 2,08 |
| `[[ ]]` con `=~` y `==`, 100000 | 1,34 | 1,01 | — | 1,33 |
| Array indexado: 100000 elementos y recorrerlo | 0,60 | 0,27 | — | 2,25 |
| Array asociativo: 50000 claves | 0,25 | 0,12 | — | 2,16 |
| `echo` y `printf` a `/dev/null`, 200000 | 0,89 | 0,52 | 0,22 | 1,72 |
| Leer 200000 líneas con `read` | 1,38 | 0,92 | 2,73 | 1,50 |
| Concatenar 20000 cadenas (`s="$s$i,"`) | 0,95 | 12,44 | 0,75 | 0,08 |
| Sustituir en una cadena de 150 KB (`${s//a/xy}`), 5 veces | 0,04 | 16,15 | — | 0,002 |
| Analizar un script de 60000 líneas (`-n`) | 0,15 | 0,02 | 0,01 | 6,80 |

### Dónde gana 42sh

**Concatenar cadenas.** `s="$s$i,"` en un bucle es la forma habitual de ir construyendo un texto. En bash el tiempo de cada vuelta crece con la longitud de la cadena, así que el total crece con su cuadrado: con 20000 vueltas, unos 12 segundos, 13 veces más que 42sh, que se queda cerca de dash.

**Reemplazos con `${s//patrón/x}`.** bash prueba, en cada posición de la cadena, todos los finales posibles de la coincidencia, aunque el patrón ocupe siempre lo mismo: el coste es cuadrático y una cadena de 1 MB tarda unos dos minutos y medio. 42sh calcula al compilar el patrón cuántos caracteres ocupa siempre (si no tiene `*` ni extglob), y entonces solo prueba ese final: la misma cadena tarda menos de 0,2 s. Está en [Mejoras sobre bash](mejoras.md#reemplazos-en-cadenas-largas).

**`read` frente a dash.** Leer un fichero línea a línea es la única prueba en que dash es el más lento: tarda el doble que 42sh.

### Dónde pierde 42sh

En el trabajo que no sale del shell: bucles, aritmética, funciones, patrones y arrays, entre 1,3 y 3 veces más lento que bash. Las razones son de diseño:

- Cada palabra pasa por el motor de expansiones completo, que construye los campos con una máscara por byte (literal, expandido o entre comillas) para decidir la división en palabras y qué es patrón.
- Antes de cada nivel de anidamiento (funciones, `eval`, `.`, aritmética, `test`, patrones) se mira la pila de C, y todo lo que vive en el heap mientras se ejecuta otra orden se apunta en la pila de limpieza, para que un hijo pueda liberarlo todo al terminar. Es lo que permite que 42sh no se caiga ni deje fugas donde bash sí, y cuesta algo en cada orden.
- bash lleva décadas de optimizaciones en sus estructuras internas; 42sh prioriza un código claro.

**Analizar un script.** El lexer guarda cada palabra con sus segmentos y su texto original, decide las palabras reservadas y los alias a la vez, y el parser construye un árbol con más información que el de bash. Analizar 60000 líneas cuesta 0,15 s; un script normal, de unos cientos de líneas, se analiza en menos de un milisegundo.

## Memoria

Máximo residente, en MB.

| Prueba | 42sh | bash | dash |
|---|---:|---:|---:|
| Arranque (`-c true`) | 2,7 | 3,4 | 1,7 |
| Bucles, aritmética, funciones, `case`, `echo`, `read` | 2,7 | 3,3 – 3,5 | 1,7 – 1,8 |
| Órdenes externas, pipelines y sustituciones | 2,7 – 2,8 | 3,4 – 3,5 | 1,8 |
| Concatenar 20000 cadenas | 3,4 | 4,0 | 2,3 |
| Sustituir en una cadena de 150 KB | 10,2 | 16,1 | — |
| Comodines: 20000 ficheros | 5,9 | 8,0 | 4,1 |
| `globstar` (`**`): 22000 rutas | 6,2 | 8,3 | — |
| Analizar un script de 60000 líneas | 2,8 | 4,2 | 1,7 |
| Array asociativo: 50000 claves | 17,9 | 18,3 | — |
| Array indexado: 100000 elementos | 33,3 | 29,4 | — |

42sh no enlaza ninguna biblioteca más que la libc (las capacidades del terminal salen de un lector propio de terminfo, sin libtinfo), y eso se nota en el arranque: 2,7 MB frente a 3,4. Solo un array indexado muy grande ocupa algo más que en bash, un 13 %.

## Repetir las medidas

```
make
tests/rendimiento/run.sh             # 42sh, bash y dash, mediana de 5
tests/rendimiento/run.sh -n 3 ./42sh bash
```

Los números cambian de una máquina a otra, pero las proporciones entre los shells se mantienen. Bajo WSL, `fork` es más caro que en un Linux nativo, así que las pruebas de órdenes externas, pipelines y sustituciones dan tiempos más altos en los tres shells.
