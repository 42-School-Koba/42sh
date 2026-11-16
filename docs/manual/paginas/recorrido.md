# Cómo se ejecuta una orden

Cada orden pasa por cinco etapas, siempre en el mismo orden. Cuando termina, el shell vuelve a empezar con la siguiente.

![Las cinco etapas de una orden](img/recorrido.svg){ .esquema }

## 1. Lectura

En un terminal, la línea se escribe con el editor propio de 42sh, en modo emacs o vi. Con `-c`, con un script o por la entrada estándar, el texto se lee tal cual.

Se lee siempre la orden completa: si falta cerrar una comilla, un paréntesis o un `fi`, el shell pide la línea siguiente con el prompt `>`.

## 2. Análisis léxico

El texto se trocea en palabras y operadores (`|`, `&&`, `>`...). En esta etapa se sustituyen los alias y se reconocen las palabras reservadas, como `if` o `while`, según dónde aparecen.

!!! ver "Para verlo"
    ```consola
    $ SH42_DEBUG_TOKENS=1 42sh -c 'ls -l $HOME/*.c > lista.txt'
    1 WORD ls
    1 WORD -l
    1 WORD $HOME/*.c = param{HOME} lit{/*.c}
    1 GREAT >
    1 WORD lista.txt
    1 NEWLINE \n
    2 EOF
    ```

## 3. Análisis sintáctico

Con las palabras se construye un árbol que refleja la estructura de la orden: qué va en un pipeline, qué une un `&&`, qué hay dentro de un `if` o de un bucle. Un error de sintaxis se detecta aquí, antes de ejecutar nada.

!!! ver "Para verlo"
    ```consola
    $ SH42_DEBUG_AST=1 42sh -c 'ls -d $HOME > /dev/null && echo hecho'
    and
      simple
        word ls
        word -d
        word $HOME
        redir > /dev/null
      simple
        word echo
        word hecho
    hecho
    ```

## 4. Expansiones

Justo antes de ejecutar cada orden, sus palabras se expanden: las llaves, la tilde, las variables, las sustituciones `$(...)`, la aritmética `$((...))` y, al final, los comodines. Por eso una variable que cambia en un bucle da un valor distinto en cada vuelta.

```consola
$ touch a.c b.c; x=mundo; echo "hola $x" {1..3} *.c $((6*7))
hola mundo 1 2 3 a.c b.c 42
```

## 5. Ejecución

Se aplican las redirecciones y se busca el nombre de la orden, en este orden:

1. una **función** definida por el usuario;
2. un **builtin**, como `cd` o `echo`;
3. un **programa** en las carpetas del `PATH`. La ruta encontrada se guarda en una tabla (`hash`) para no buscarla otra vez.

Un programa se ejecuta en un proceso hijo, y el shell espera a que termine. Su código de salida queda en `$?`.

El resto de esta parte cuenta cada etapa por dentro: [Lexer y parser](analisis.md), [Motor de expansiones](motor.md) y [Ejecución](ejecucion.md), con los [trabajos y las señales](senales.md), la [memoria](memoria.md) y el [terminal](terminal.md).

Entre una orden y la siguiente, el shell avisa de los trabajos en segundo plano que han terminado y ejecuta las trampas (`trap`) de las señales que hayan llegado.
