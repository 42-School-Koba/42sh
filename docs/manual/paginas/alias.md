# Alias

Un alias es un nombre corto para el principio de una orden. Se sustituye al leer la línea, antes de analizarla, solo cuando es la primera palabra de una orden.

```consola
$ alias ll='ls -l' saluda='echo hola,'
$ saluda mundo
hola, mundo
$ alias
alias ll='ls -l'
alias saluda='echo hola,'
$ unalias saluda; alias saluda
42sh: alias: saluda: not found
```

| Orden | Qué hace |
| --- | --- |
| `alias nombre=valor` | Define un alias |
| `alias`, `alias -p`, `alias nombre` | Los lista, o muestra uno |
| `unalias nombre`, `unalias -a` | Borra uno, o todos |

Si el valor acaba en un espacio, la palabra siguiente también se mira como alias. Un alias puede usar otros, pero no a sí mismo: `alias ls='ls --color'` funciona sin bucles.

```consola
$ alias sudo='sudo ' ver='echo viendo'
$ alias ls='ls -1'; touch b a; ls
a
b
```

## Cuándo se expanden

En modo interactivo, siempre. En un script, solo con `shopt -s expand_aliases`. Como se sustituyen al leer, un alias definido en una línea no vale hasta la línea siguiente:

```consola
$ 42sh -c 'shopt -s expand_aliases
> alias hola="echo hola"
> hola'
hola
```

Para algo más que un prefijo (argumentos en medio, condiciones) es mejor una función.
