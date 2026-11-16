# Variables y arrays

## Variables del shell y del entorno

`nombre=valor` crea o cambia una variable del shell, sin espacios alrededor del `=`. El nombre empieza por una letra o `_` y sigue con letras, cifras o `_`. Una variable del shell solo la ve el shell; para que la vean los programas que lanza hay que **exportarla** al entorno.

```consola
$ color=verde
$ 42sh -c 'echo "hijo: [$color]"'
hijo: []
$ export color
$ 42sh -c 'echo "hijo: [$color]"'
hijo: [verde]
$ color=azul 42sh -c 'echo "solo para esta orden: $color"'
solo para esta orden: azul
$ unset color; echo "[$color]"
[]
```

| Orden | Qué hace |
| --- | --- |
| `export x`, `export x=v` | Exporta al entorno; `export -n x` deja de exportarla; `export -p` las lista |
| `unset x` | Borra la variable (`unset -f` una función) |
| `set` | Lista todas las variables y funciones |
| `readonly x=v` | Variable de solo lectura: no se puede cambiar ni borrar |
| `declare`, `typeset` | Crea variables con atributos y las lista (`declare -p x`) |
| `local x=v` | Variable local de una función |
| `env` | No es un builtin: el programa que lista el entorno |

`x+=texto` añade al final del valor. Las variables que el propio shell usa o pone, como `PATH`, `HOME`, `RANDOM` o `SECONDS`, están en la referencia de [variables](variables.md).

## Atributos

`declare` da atributos a una variable:

| Opción | Atributo |
| --- | --- |
| `-i` | Entero: lo que se asigna se evalúa como aritmética |
| `-l`, `-u` | Lo que se asigna se pasa a minúsculas / mayúsculas |
| `-r` | Solo lectura |
| `-x` | Exportada |
| `-n` | Referencia: el nombre de otra variable, que es la que se lee y se cambia |
| `-a`, `-A` | Array indexado / asociativo |
| `-g` | Dentro de una función, global en vez de local |

```consola
$ declare -i n=2+3; n+=10; echo $n
15
$ declare -u grito=hola; echo $grito
HOLA
$ declare -n ref=grito; ref=adiós; echo $grito
ADIÓS
$ declare -p n grito
declare -i n="15"
declare -u grito="ADIÓS"
```

## Arrays

Un **array indexado** guarda valores por número, desde 0. Un **array asociativo** los guarda por nombre, y hay que declararlo con `declare -A`.

```consola
$ frutas=(pera manzana "uva negra")
$ frutas+=(kiwi); frutas[10]=mango
$ echo ${frutas[0]} ${#frutas[@]} "${frutas[2]}" ${!frutas[@]}
pera 5 uva negra 0 1 2 3 10
$ for f in "${frutas[@]:1:2}"; do echo "- $f"; done
- manzana
- uva negra
$ declare -A edad=([ana]=30 [luis]=25)
$ edad[eva]=41; echo ${edad[luis]} ${#edad[@]}
25 3
$ unset 'frutas[1]'; declare -p frutas
declare -a frutas=([0]="pera" [2]="uva negra" [3]="kiwi" [10]="mango")
```

| Forma | Qué da |
| --- | --- |
| `${a[i]}` | Un elemento (`$a` es `${a[0]}`); un índice negativo cuenta desde el final |
| `${a[@]}`, `${a[*]}` | Todos los elementos, como `$@` y `$*` |
| `${#a[@]}` | Cuántos elementos hay |
| `${!a[@]}` | Los índices o las claves |
| `${a[@]:i:n}` | `n` elementos desde el `i` |

Las operaciones de `${x...}` (`#`, `%`, `/`, `^^`...) valen también con `[@]`, y se aplican a cada elemento. `mapfile` (o `readarray`) lee las líneas de un fichero en un array, y `read -a` las palabras de una línea.

## Leer valores

`read` lee una línea de la entrada y la reparte en variables por las palabras:

```consola
$ echo "Ana García 30" | { read nombre resto; echo "$nombre / $resto"; }
Ana / García 30
$ IFS=: read -r usuario _ uid _ <<< "root:x:0:0:root:/root:/bin/bash"; echo $usuario $uid
root 0
$ mapfile -t lineas < <(printf 'a\nb\n'); echo ${#lineas[@]} ${lineas[1]}
2 b
```

Sus opciones: `-r` no trata `\` como escape, `-p texto` escribe un prompt, `-s` no muestra lo que se escribe, `-t segundos` espera como mucho ese tiempo, `-n N` lee `N` caracteres, `-d c` lee hasta `c` en vez del salto de línea, `-a` guarda en un array, `-u fd` lee de otro descriptor, y `-e` usa el editor de línea.
