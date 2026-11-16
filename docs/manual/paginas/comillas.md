# Comillas

Las comillas, que el enunciado llama inhibidores, quitan el significado especial a los caracteres: espacios, `$`, `*`, `|`, `;`... Hay cinco formas.

| Forma | Qué protege |
| --- | --- |
| `\c` | Solo el carácter siguiente. `\` al final de una línea la une con la siguiente |
| `'...'` | Todo, sin excepción. Dentro no puede ir otra `'` |
| `"..."` | Todo salvo `$`, `` ` `` y `\` delante de `$`, `` ` ``, `"`, `\` o un salto de línea |
| `$'...'` | Como `'...'`, pero entiende las secuencias de C: `\n`, `\t`, `\e`, `\x41`, `é`... |
| `$"..."` | Como `"..."`; en bash traduce el texto según el idioma, y 42sh lo deja tal cual |

```consola
$ x=mundo
$ echo hola\ \ $x 'hola $x' "hola $x" "\$x vale \"$x\""
hola  mundo hola $x hola mundo $x vale "mundo"
$ echo $'una\tcon tabulador' $'é'
una	con tabulador é
$ echo "a*b" a\*b '*'
a*b a*b *
```

## Comillas y palabras

Sin comillas, el resultado de una variable o de una sustitución se parte en palabras por los espacios (o por lo que diga `IFS`) y cada palabra se expande como patrón. Entre comillas dobles es una sola palabra, tal cual. Por eso conviene poner siempre `"$x"`:

```consola
$ x='uno   dos'
$ printf '[%s]\n' $x "$x"
[uno]
[dos]
[uno   dos]
```

`"$@"` es la excepción útil: da cada argumento como una palabra aparte, aunque tenga espacios.

## Comentarios

Fuera de comillas, `#` al principio de una palabra empieza un comentario hasta el final de la línea. Dentro de una palabra es un carácter normal:

```consola
$ echo uno#dos # esto no sale
uno#dos
```

En modo interactivo los comentarios valen igual, porque la opción `interactive_comments` está activada.
