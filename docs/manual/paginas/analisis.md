# Lexer y parser

El texto de una orden pasa por dos etapas antes de ejecutarse: el **lexer** lo trocea en tokens y el **parser** construye con ellos el árbol de la orden. Las dos están escritas a mano, sin generadores.

## El lexer

Un token es un operador (`|`, `&&`, `>`, `;;`...) o una **palabra**. Una palabra no es solo texto: guarda su texto original y la lista de sus **segmentos** (`t_part`), cada uno con su tipo: literal, entre comillas simples, entre dobles, `$x`, `${...}`, `$(...)`, `` `...` ``, `$((...))`, `<(...)`... Así, lo que ya se ha leído no se vuelve a analizar al expandir: las expansiones trabajan con los segmentos.

```consola
$ SH42_DEBUG_TOKENS=1 42sh -c 'echo "a $x" > f'
1 WORD echo
1 WORD "a $x" = "lit{a } "param{x}
1 GREAT >
1 WORD f
1 NEWLINE \n
2 EOF
```

El lexer decide también lo que depende de la posición:

- Las **palabras reservadas** (`if`, `do`, `}`...) solo lo son donde puede empezar una orden, o donde la sintaxis las espera, como `in` en un `for`. Lo sabe por los tokens anteriores.
- Los **alias** se sustituyen en la misma posición, y el texto del alias se vuelve a leer como entrada.
- Los **heredocs** se leen al llegar al salto de línea, en el orden en que se abrieron.
- Dentro de `[[ ]]` cambia de modo: `<`, `>` y `(` no son redirecciones ni subshells.
- Los patrones de `case` y los arrays (`a=(1 2)`, `a[i]=x`) se leen como parte de la palabra.

Las construcciones anidadas (`$(` dentro de `"` dentro de `${`...) se leen con una pila propia y un contador común con tope de 1000 niveles: más allá da `syntax error: nesting too deep` en vez de agotar la pila de C.

## El parser

Es descendente recursivo: una función por regla de la gramática de bash (lista, `&&`/`||`, pipeline, orden simple, cada compuesto). Cada vez que se le llama, `parser_next` devuelve una orden completa: en modo interactivo, si a la orden le falta algo (un `fi`, una comilla, un `|` al final), pide al lexer la línea siguiente, que la lee con `PS2`.

Los nodos están en `inc/parser/ast.h`: listas, `&&`, `||`, pipelines, órdenes simples, subshells, grupos, `if`, `while`, `until`, `for`, `select`, `case`, funciones, `(( ))`, `for (( ))`, `[[ ]]` y `coproc`.

```consola
$ SH42_DEBUG_AST=1 42sh -c 'if [[ -f x ]]; then cat x | wc -l; fi'
if
  condition
    conditional
      unary -f
        word x
  then
    pipeline
      command
        simple
          word cat
          word x
      command
        simple
          word wc
          word -l
```

Las cadenas largas de `&&`, `||` y `elif` se leen en un bucle y no por recursión, así que no tienen tope. Un error de sintaxis da el mismo mensaje que bash y descarta la orden; en modo interactivo, el shell sigue con la siguiente línea.

## Pruebas

Los tests del parser (`tests/parser/`) comparan con `bash -n` si una entrada es válida, los mensajes de error y, para los casos escritos a mano, los tokens y el árbol. Un fuzzer de libFuzzer (`make fuzz`) le da entradas al azar.
