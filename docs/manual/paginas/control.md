# Control del flujo

## Condiciones

`if` ejecuta una lista de órdenes y mira su código de salida: 0 es verdadero y cualquier otro, falso.

```consola
$ if grep -q root /etc/passwd; then echo "hay root"; elif true; then echo nunca; else echo no; fi
hay root
```

Para comparar se usan `test` (o `[ ]`) y `[[ ]]`:

```consola
$ x=5
$ [ "$x" -gt 3 ] && echo "mayor que 3"
mayor que 3
$ [[ $x == [0-9] && -d /tmp ]] && echo "una cifra, y /tmp existe"
una cifra, y /tmp existe
$ [[ "versión 5.2" =~ ([0-9]+)\.([0-9]+) ]] && echo "${BASH_REMATCH[1]} y ${BASH_REMATCH[2]}"
5 y 2
$ (( x * 2 > 8 )) && echo "el doble pasa de 8"
el doble pasa de 8
```

| Prueba | Verdadera si |
| --- | --- |
| `-e f`, `-f f`, `-d f`, `-L f` | `f` existe / es un fichero normal / un directorio / un enlace simbólico |
| `-b f`, `-c f`, `-p f`, `-S f` | `f` es un dispositivo de bloques / de caracteres / una tubería / un socket |
| `-r f`, `-w f`, `-x f`, `-s f` | Se puede leer / escribir / ejecutar / no está vacío |
| `-u f`, `-g f`, `-k f` | Tiene el bit setuid / setgid / sticky |
| `a -nt b`, `a -ot b`, `a -ef b` | `a` es más nuevo / más viejo que `b`, son el mismo fichero |
| `-z s`, `-n s`, `s` | La cadena está vacía / no lo está |
| `s1 = s2`, `s1 != s2`, `s1 < s2` | Cadenas iguales, distintas, en orden |
| `n1 -eq n2` (y `-ne -lt -le -gt -ge`) | Comparación de números |
| `-v x`, `-o opción` | La variable existe, la opción está activa |
| `! e`, `e1 -a e2`, `e1 -o e2`, `( e )` | Negación, y, o, agrupación |

`[[ ]]` es una palabra reservada, no un builtin, y tiene ventajas: no parte las variables en palabras, `==` y `!=` comparan con un patrón (`[[ $f == *.c ]]`), `=~` con una expresión regular extendida (los grupos quedan en `BASH_REMATCH`), y se usan `&&`, `||` y paréntesis sin escapar. `(( ))` evalúa aritmética y da verdadero si el resultado no es 0.

## `case`

`case` compara una palabra con patrones, como los de las rutas. `;;` termina, `;&` sigue con el bloque siguiente sin comparar y `;;&` sigue comparando.

```consola
$ for f in foto.jpg notas.TXT script.sh; do
>   case $f in
>     *.jpg|*.png) echo "$f: imagen" ;;
>     *.[tT][xX][tT]) echo "$f: texto" ;;
>     *) echo "$f: otro" ;;
>   esac
> done
foto.jpg: imagen
notas.TXT: texto
script.sh: otro
```

## Bucles

```consola
$ for x in uno dos; do echo $x; done
uno
dos
$ for (( i = 0; i < 3; i++ )); do echo -n "$i "; done; echo
0 1 2 
$ n=3; while (( n > 0 )); do echo -n "$n "; (( n-- )); done; echo
3 2 1 
$ until [[ -e listo ]]; do touch listo; echo creado; done
creado
```

`for x; do` sin `in` recorre los argumentos (`"$@"`). `break` sale del bucle y `continue` pasa a la vuelta siguiente; los dos aceptan un número para salir de varios bucles anidados.

```consola
$ for i in 1 2 3 4 5; do (( i == 2 )) && continue; (( i == 4 )) && break; echo $i; done
1
3
```

## `select`

`select` escribe un menú numerado con `PS3` como prompt, lee la respuesta y deja la opción en la variable y lo escrito en `REPLY`. Se repite hasta un `break` o el fin de la entrada.

```consola
$ printf '2\n' | { select color in rojo verde azul; do echo "elegido: $color ($REPLY)"; break; done; }
1) rojo
2) verde
3) azul
#? elegido: verde (2)
```

## `set -e` y las trampas

Con `set -e` (`errexit`), un script se para en la primera orden que falla, salvo dentro de una condición. `trap 'orden' SEÑAL` ejecuta la orden al llegar la señal; además de las señales hay cuatro trampas especiales: `EXIT` (al salir), `ERR` (cuando una orden falla), `DEBUG` (antes de cada orden) y `RETURN` (al volver de una función).

```consola
$ 42sh -c 'trap "echo adiós" EXIT; trap "echo falló: \$BASH_COMMAND" ERR; false; echo sigue'
falló: false
sigue
adiós
```

## Palabras reservadas

Estas palabras solo son especiales en la posición de una orden (o, como `in` y `do`, donde la sintaxis las espera); en cualquier otro sitio son palabras normales.

| Palabras | Para qué |
| --- | --- |
| `if` `then` `elif` `else` `fi` | Condiciones |
| `case` `in` `esac` | `case` |
| `for` `select` `while` `until` `do` `done` | Bucles y menús |
| `{` `}` | Grupos |
| `[[` `]]` | Condiciones de `[[ ]]` |
| `!` | Invertir el código de salida |
| `function` | Definir funciones |
| `time` | Medir un pipeline |
| `coproc` | Coprocesos |
