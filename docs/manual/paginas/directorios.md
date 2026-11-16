# Directorios

## `cd` y `pwd`

`cd dir` cambia el directorio actual. Sin argumento va a `HOME`, y `cd -` vuelve al anterior (`OLDPWD`) y lo escribe. `pwd` escribe el directorio actual.

```consola
$ mkdir -p proyecto/src; cd proyecto/src; pwd | grep -o 'proyecto.*'
proyecto/src
$ cd ..; cd - > /dev/null; basename "$PWD"
src
```

Por defecto, `cd` sigue los enlaces simbólicos de forma lógica: `cd enlace/..` vuelve a donde estaba, y `PWD` muestra el camino con el enlace. Con `cd -P` (o `set -P`) usa el camino físico, ya resuelto.

```consola
$ mkdir -p real/dentro; ln -s real/dentro atajo
$ cd atajo; basename "$PWD"; pwd -P | grep -o 'real.*'
atajo
real/dentro
$ cd ..; basename "$PWD"
trabajo
```

## `CDPATH`

`CDPATH` es una lista de directorios separados por `:` en los que `cd` busca un nombre relativo. Cuando lo encuentra ahí, escribe el directorio al que ha ido.

```consola
$ mkdir -p base/destino; CDPATH=:base; cd destino | grep -o 'base.*'
base/destino
```

Con `shopt -s cdspell`, `cd` corrige un error de una letra en un nombre de directorio; con `autocd`, escribir el nombre de un directorio como orden entra en él; y con `cdable_vars`, `cd x` va al directorio que guarde la variable `x`.

## La pila de directorios

`pushd dir` entra en `dir` y guarda el anterior en una pila; `popd` vuelve al último guardado; `dirs` muestra la pila, con el actual primero.

```consola
$ cd; mkdir -p a b
$ pushd a > /dev/null; pushd ../b > /dev/null; dirs
~/b ~/a ~
$ popd; dirs -v
~/a ~
 0  ~/a
 1  ~
```

`pushd +N` y `popd +N` giran o quitan el elemento `N` de la pila, `dirs -c` la vacía y `DIRSTACK` es la pila como array. `~+N` y `~-N` son sus elementos en cualquier palabra.
