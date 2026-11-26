# Mejoras sobre bash

42sh toma bash 5.2 como referencia de compatibilidad: lo que funciona en bash funciona igual en 42sh, con la misma sintaxis, la misma semántica, la misma salida, los mismos códigos de salida y los mensajes de error con el mismo formato. Un script escrito para bash no tiene que saber que lo ejecuta 42sh.

Compatible no quiere decir copiar también los fallos. Donde bash se cae, se cuelga, pierde datos, da un resultado que contradice su propio manual o deja la pantalla con basura, 42sh lo hace bien. El criterio es que el cambio no rompa nada que funcione en bash: ningún script correcto depende de que bash se caiga con una entrada enorme o de que un mensaje salga con un byte suelto. Además, en tres casos en que bash se aparta de POSIX, 42sh sigue a POSIX.

Cada apartado dice qué hace bash y qué hace 42sh, y casi todos llevan un ejemplo que se puede copiar. Cada mejora tiene sus casos en `tests/shell/casos/mejoras.txt`: son de tipo `mejora` y llevan la salida esperada escrita en el propio caso, porque compararlos con bash no tendría sentido.

| Tema | Mejoras | Qué cambia |
|------|--------:|------------|
| [Estabilidad](#estabilidad) | 16 | bash se cae, se cuelga o agota la memoria; 42sh da un error y sigue |
| [Resultados correctos](#resultados-correctos) | 13 | bash da un resultado que contradice su manual o su definición |
| [Mensajes y trazas](#mensajes-y-trazas) | 4 | mensajes con bytes sueltos o que dependen de cómo se invoca |
| [Editor de línea, historial y modo interactivo](#editor-de-linea-historial-y-modo-interactivo) | 10 | pantalla con restos, historial que pierde órdenes, teclas que fallan |
| [Autocompletado](#autocompletado) | 10 | Tab que reescribe mal la línea, tarda o no sabe qué completar |
| [Arranque y shell restringido](#arranque-y-shell-restringido) | 3 | opciones de arranque y modo restringido |
| [Donde POSIX y bash no coinciden](#donde-posix-y-bash-no-coinciden) | 3 | bash incumple POSIX y 42sh sigue el estándar |
| [Ausencias](#ausencias) | 3 | lo que bash tiene y 42sh no, a propósito |

## Estabilidad

Entradas con las que bash se cae con `SIGSEGV`, se queda colgado o agota la memoria. Un script malicioso, generado o simplemente con un error basta para tirar el shell. 42sh da un error, descarta la orden y sigue vivo. La mayoría se resuelven con una guarda de pila: antes de cada nivel de recursión (funciones, `eval`, `.`, aritmética, `test`, patrones, trampas), 42sh mira cuánta pila de C lleva gastada y, pasados tres cuartos del límite, para.

### Anidamiento sin límite


**bash:** analiza las construcciones anidadas de forma recursiva y sin tope. Con unos miles de `$(`, `"$(`, `[[ (` o de `&&` dentro de `[[ ]]` agota la pila y muere con `SIGSEGV`. Un script malicioso o generado basta para tirar el shell.

**42sh:** el parser y el lexer comparten un contador de anidamiento con tope 1000. Más allá da `syntax error: nesting too deep` y el shell sigue vivo. El tope está medido: el peor caso, `"$(echo "` anidado, gasta la pila hacia los 6700 niveles sin ASan y los 2200 con ASan, así que 1000 deja margen. Con una pila pequeña (`ulimit -s`) esos 1000 niveles no caben, así que el mismo punto mira también la guarda de pila de las funciones y da el mismo error antes de agotarla.

```consola
$ 42sh -c "$(printf '$(%.0s' {1..1200})"
42sh: -c: line 1: syntax error: nesting too deep
```

### Recursión infinita de funciones, `eval` y `.`


**bash:** sin `FUNCNEST`, una función que se llama a sí misma sin fin gasta la pila de C hasta morir con `SIGSEGV`. Lo mismo pasa con un fichero que se lee a sí mismo con `.` (hacia los 3900 niveles) y con un `eval` que se evalúa a sí mismo: `EVALNEST_MAX` y `SOURCENEST_MAX` existen en el código de bash pero vienen desactivados.

**42sh:** antes de cada llamada, `eval` o `.` mira cuánta pila de C lleva gastada, comparando la dirección actual con la de `main`. Si pasa de tres cuartos del límite (`RLIMIT_STACK`, o 8 MiB si no tiene), no anida más: da el mensaje de bash con la profundidad alcanzada y descarta la orden, como cuando se pasa de `FUNCNEST`, y el shell sigue vivo. No hay un tope fijo: un script que en bash recursa 5000 niveles sin caerse también funciona aquí. Una guarda de pila y no un contador, porque lo que gasta cada nivel depende de lo que hay en medio: un `.` con su parser gasta unas diez veces más que una llamada simple (sin guarda, 42sh se caía hacia los 870 `.` anidados), y ASan multiplica el gasto por tres. `FUNCNEST` sigue mandando si es menor.

```consola-aprox
$ 42sh -c 'f() { f; }; f'
environment: line 1: f: maximum function nesting level exceeded (10081)
$ 42sh -c 'a="eval \"\$a\""; eval "$a"'
42sh: line 1: eval: maximum eval nesting level exceeded (5617)
```

### Expresiones aritméticas muy anidadas


**bash:** el evaluador aritmético (`expr.c`) es recursivo y solo limita los niveles de variables que se evalúan dentro de otras (1024). Los paréntesis, los operadores unarios, `?:`, `**` y las asignaciones encadenadas no tienen tope: con unos 16000 paréntesis anidados, o una cadena larga de `-` o de `a=b=c=...`, agota la pila y muere con `SIGSEGV`.

**42sh:** el evaluador sigue a `expr.c`, salvo los operadores binarios que asocian por la izquierda (de `||` a `*`, `/` y `%`), que se leen en un solo bucle por precedencias en vez de con una función por nivel: un paréntesis atraviesa 7 funciones en lugar de 16. En cada punto donde anida (paréntesis, unarios, `?:`, `**`, asignaciones y variables) mira la pila de C con la misma guarda que las funciones, `eval` y `.`. Al pasar de tres cuartos del límite da `expression recursion level exceeded`, el mensaje de bash para la recursión de variables, y el shell sigue vivo. Medido con la pila de 8 MB: unos 14000 paréntesis anidados (bash llega a unos 15800 antes de caerse); ninguna expresión real se acerca.

```
$ 42sh profundo.sh        # echo $(( ((((…1…)))) )) con 200000 paréntesis
profundo.sh: line 1: ((((…1…)))) : expression recursion level exceeded (error token is "((((…")
```

### `test` con paréntesis muy anidados


**bash:** `test` y `[` evalúan los paréntesis de forma recursiva y sin tope. Con unos 104000 `(` seguidos (fáciles de reunir con `"$@"`) agota la pila y muere con `SIGSEGV`.

**42sh:** cada paréntesis pasa por la misma guarda de pila que la aritmética. Al pasar de tres cuartos del límite da `expression recursion level exceeded`, `test` devuelve 2 y el shell sigue vivo. Medido: unos 39000 paréntesis sin ASan; por debajo, el resultado y los mensajes son los de bash. Las cadenas de `-a` y `-o` se evalúan en un bucle, sin recursión.

```consola
$ 42sh -c 'set -- $(yes "(" | head -200000); test "$@" a; echo $?'
42sh: line 1: test: expression recursion level exceeded
2
```

### Cadenas enormes de `&&`, `||` y `elif`


**bash:** `a && b && c ...` es un árbol que crece por un lado, y bash lo ejecuta de forma recursiva: con unos 200000 `&&` o `||`, fuera o dentro de `[[ ]]`, agota la pila y muere con `SIGSEGV`. Una cadena de `elif` la lee su gramática con una pila de tamaño fijo: pasados unos 2500 `elif` da un error de sintaxis.

**42sh:** las cadenas de `&&` y `||`, las de `[[ ]]` y las de `elif` se leen, se ejecutan, se copian, se liberan y se escriben (`declare -f`, el texto de los trabajos) en un bucle, sin recursión, con el mismo resultado y el mismo texto que bash. No tienen tope.

```consola
$ 42sh -c 'eval "true$(printf " && true%.0s" {1..200000})"; echo $?'
0
```

### Patrones con miles de `*` o muy anidados


**bash:** el motor de patrones baja un nivel de recursión por cada `*` y por cada patrón de extglob anidado: `[[ $x == *a*a*a... ]]` con decenas de miles de `*`, o `@(@(@(...)))` muy anidado, agotan la pila y muere con `SIGSEGV`. Lo mismo en `case`, `${x#patrón}` y la expansión de rutas.

**42sh:** un patrón sin extglob, o lo que va detrás del último patrón de extglob, se compara en un bucle: cuando algo no coincide, el último `*` toma un carácter más, sin recursión. Lo de antes baja por recursión con la guarda de pila, y si se agota, la comparación entera da que no coincide sin seguir buscando. Comparar patrones de extglob anidados cuesta el cubo de la profundidad, así que uno con más de 128 niveles no coincide con nada; ningún patrón real se acerca.

```consola
$ 42sh -c 'p=$(printf "*a%.0s" {1..50000}); x=$(printf "a%.0s" {1..50000}); [[ $x == $p ]]; echo $?'
0
```

### Repeticiones de extglob que se pueden partir de muchas formas


**bash:** `+(...)` y `*(...)` prueban todas las formas de partir la cadena en trozos que coincidan con alguna alternativa. Con una alternativa que toma cualquier cosa o nada, como en `+(*|l)`, una cadena que al final no coincide se parte de 2^n formas: `[[ $s == +(*|l)y ]]` con 20 caracteres tarda 17 s, y con 24, más de un minuto. Además, en `@()` y `?()` se prueban todos los cortes de cada trozo aunque lo que sigue ocupe siempre lo mismo: con 2000 caracteres, `${s//@(a)/Y}` tarda 0,6 s, y `${s//?(a)b/Q}`, 2,7 s.

**42sh:** cada comparación guarda el resultado de cada patrón de extglob contra cada trozo de la cadena, así que cada uno se calcula una sola vez y el coste deja de ser exponencial (como mucho 512 K resultados, unos 24 MB; con la tabla llena sigue comparando sin guardar más). Y si lo que sigue a un `@()`, `?()` o `!()` no tiene `*` ni extglob, su longitud es fija y el patrón solo puede acabar en un sitio. Con 2000 caracteres, cada una de esas órdenes tarda menos de 0,15 s.

```consola
$ 42sh -O extglob -c 's=$(printf "l%.0s" {1..2000})x; [[ $s == +(*|l)y ]]; echo $?'
1
```

### Reemplazos en cadenas largas

**bash:** `${s//patrón/x}` prueba, en cada posición de la cadena, todos los finales posibles de la coincidencia, del más largo al más corto, aunque el patrón ocupe siempre lo mismo. El coste crece con el cuadrado de la longitud: con una cadena de 1 MB, `${s//a/xy}` tarda unos dos minutos y medio.

**42sh:** un patrón sin `*` ni extglob (`a`, `?`, `[ab]`, `\*`) ocupa siempre los mismos caracteres, así que en cada posición solo prueba ese final. La misma orden tarda menos de 0,2 s. Con `*` o extglob prueba todos los finales, como bash.

```consola
$ 42sh -c 's=$(printf "abc%.0s" {1..350000}); t=${s//a/xy}; echo ${#t}'
1400000
```

### Expresiones regulares con miles de paréntesis


**bash:** `[[ x =~ $r ]]` compila la expresión con `regcomp`, que baja un nivel de recursión por cada paréntesis anidado: con unos 12000 agota la pila y muere con `SIGSEGV`.

**42sh:** antes de `regcomp` cuenta cuánto se anidan los paréntesis y lo compara con la pila que queda (unos 700 bytes por nivel en glibc, medidos; se cuentan 1024). Si no cabe, `[[ ]]` da 2, como con una expresión que no compila, y el shell sigue vivo.

```consola
$ 42sh -c 'r=$(printf "(%.0s" {1..100000})x$(printf ")%.0s" {1..100000}); [[ x =~ $r ]]; echo $?'
2
```

### Trampas que se disparan a sí mismas


**bash:** una trampa que vuelve a mandar su señal, como `trap 'kill -USR1 $$' USR1`, se ejecuta dentro de sí misma sin fin, agota la pila y muere con `SIGSEGV`.

**42sh:** cada trampa pasa por la guarda de pila de las funciones. Si se agota, avisa con `trap: maximum trap nesting level exceeded`, no la ejecuta y el script sigue.

```consola
$ 42sh -c 'trap "kill -USR1 \$\$" USR1; kill -USR1 $$; echo sigue'
42sh: line 1: trap: maximum trap nesting level exceeded
sigue
```

### `return` en la trampa RETURN


**bash:** un `return` dentro de la trampa RETURN vuelve a disparar la trampa, y así sin fin: `f(){ trap 'echo r; return' RETURN; :; }; f` escribe `r` hasta que se le acaba la memoria.

**42sh:** el `return` termina la trampa, la función devuelve su estado y el script sigue.

```consola
$ 42sh -c "f(){ trap 'echo r; return' RETURN; return 2; }; f; echo fin \$?"
r
fin 2
```

### Expansión de llaves enorme


**bash:** genera todos los resultados de una expansión de llaves antes de seguir, sin tope. `echo {1..99999999}` o `{a..z}{a..z}{a..z}{a..z}{a..z}{a..z}` reservan cientos de megas o gigas, y en una máquina con poca memoria el proceso muere sin dar un mensaje. Solo una secuencia de más de `INT_MAX` términos se queda sin expandir.

**42sh:** genera los resultados de uno en uno, sin guardarlos todos a la vez, y si una palabra pasa de 2000000 da `brace expansion: too many words (more than 2000000)` y descarta la orden, como un error de expansión. Por debajo del tope, el resultado es el de bash; por encima de `INT_MAX` términos la secuencia se queda como texto, también como en bash.

```consola
$ 42sh -c 'echo {1..3000000}
> echo sigue $?'
42sh: line 1: brace expansion: too many words (more than 2000000)
sigue 1
```

### `${x@P}` que se contiene a sí mismo


**bash:** con `promptvars`, `${x@P}` expande el valor de `x` como un prompt, y si el valor contiene `${x@P}`, vuelve a expandirse dentro de sí mismo sin fin: `x='${x@P}'; echo "${x@P}"` agota la pila y muere con `SIGSEGV`.

**42sh:** la guarda de pila corta la recursión con el error de bash para un texto que no se puede expandir, `bad substitution`, y como bash cuando falla la expansión de un prompt, ese nivel queda sin expandir. Si salta la guarda, los niveles que siguen abiertos tampoco expanden más: con dos `${x@P}` en el valor, cortar solo el nivel más hondo dejaría las demás ramas abiertas, 2 elevado a miles de expansiones, y el shell no acabaría nunca.

```consola
$ 42sh -c "x='\${x@P} \${x@P}'; y=\${x@P}; echo sigue \$?"
42sh: line 1: ${x@P} ${x@P}: bad substitution
sigue 0
```

### `command_not_found_handle` que no encuentra una orden


**bash:** si una orden no existe y está definida `command_not_found_handle`, la llama en un hijo. Si dentro de la función tampoco existe alguna orden, ese hijo vuelve a llamarla en otro hijo, y así sin fin: `command_not_found_handle() { otra; }` y una orden que no existe dejan el shell colgado, creando procesos uno detrás de otro.

**42sh:** dentro de la función (y en sus hijos) no se vuelve a llamar: una orden que tampoco existe da el aviso de siempre, `command not found`, y la función sigue.

```consola
$ 42sh -c 'command_not_found_handle() { echo "no está: $1"; otra; return 3; }; noexiste; echo "rc=$?"'
no está: noexiste
environment: line 1: otra: command not found
rc=3
```

### `extdebug`: devolver 2 al entrar en una función


**bash:** con `extdebug`, la trampa DEBUG que devuelve 2 dentro de una función hace `return`. Si lo hace en la entrada de la función (la trampa que va antes del cuerpo, con `set -T`) y hay una trampa RETURN, bash se queda colgado.

**42sh:** la función vuelve con 2 sin ejecutar el cuerpo ni la trampa RETURN, como con cualquier otro código distinto de 0 en ese punto.

```consola
$ 42sh -c 'shopt -s extdebug; f(){ echo cuerpo; }; trap "echo r" RETURN; trap "[[ \${FUNCNAME[0]} != f ]] || (exit 2)" DEBUG; f; echo $?'
2
```

### `HOSTFILE`


**bash:** un `$include` del propio fichero (o un ciclo de ellos) agota la pila y bash se cae con `Segmentation fault` en cuanto se completa una máquina o se ejecuta `compgen -A hostname`. Una línea de más de 254 caracteres se parte en dos, y un nombre largo sale cortado. Y aunque el manual dice que con `HOSTFILE` sin valor o que no se puede leer se usa `/etc/hosts`, no da ninguna máquina.

**42sh:** no vuelve a leer un fichero que ya se está leyendo (y no pasa de 32 niveles de `$include`), lee las líneas enteras, y con `HOSTFILE` sin valor o ilegible usa `/etc/hosts`, como dice el manual.

## Resultados correctos

Casos en los que bash no se cae, pero da un resultado que contradice su propio manual, la definición del operador o lo que hace en un caso parecido. 42sh da el que corresponde. Ningún script que funcione en bash depende de estos fallos, así que corregirlos no rompe nada.

### Coincidencias de extglob


**bash:** algunos patrones de extglob dan un resultado que contradice la propia definición de los operadores, y a veces al mismo bash. Suele pasar con un `*` delante de un patrón que coincide con la cadena vacía (`+(|)`, `@()`, `+()`) o con un `!(...)`. `[[ ab == *+(|) ]]` no coincide, aunque `*` toma `ab` y `+(|)` la cadena vacía. `[[ '' == *!(|) ]]` coincide, aunque `!(|)` exige al menos un carácter. Con `s=b`, `${s##*!(b)b}` quita la `b` y `${s#*!(b)b}` no quita nada, cuando el prefijo más corto que coincide es justo esa `b`. Lo mismo en `case`, `${s%...}` y `${s%%...}`. En una prueba diferencial de 20000 patrones al azar, bash falla en 183.

**42sh:** sigue la definición en todos los casos. `tests/fuzz/extglob.py` genera patrones y cadenas al azar y compara `[[ ]]`, `case`, `#`, `##`, `%` y `%%` con un comparador de referencia escrito aparte por fuerza bruta. 42sh coincide con él en todos los casos, y bash, en unos 9 de cada 1000, no.

```consola
$ 42sh -O extglob -c '[[ ab == *+(|) ]]; echo $?; s=b; echo "[${s#*!(b)b}]"'
0
[]
```

### `$'...'` dentro de `"${x:-...}"`


**bash:** con `extquote`, que viene activada, traduce `$'...'` al leer la línea y después vuelve a buscar dónde acaba el `${...}` sobre el texto ya traducido. Una `}` o una comilla dentro de `$'...'` cortan entonces la palabra: `"${x:-$'a}b'}"` da `ab}`, y `"${x:-$'\''}"` da `bad substitution: no closing '}'`.

**42sh:** lo que va dentro de `$'...'` es parte de la palabra, como fuera de comillas: da `a}b` y `'`.

```consola
$ 42sh -c 'x=; echo "[${x:-$'"'"'a}b'"'"'}]"'
[a}b]
```

### Referencias a un elemento de un array


**bash:** admite `declare -n r='a[1]'`, y `$r`, las asignaciones y `unset r` van al elemento, pero otras formas no lo siguen: `[[ -v r ]]` y `test -v r` dan falso aunque el elemento tenga valor, `${#r}` da 0 y `${r:=palabra}` asigna el elemento pero da el valor del elemento 0.

**42sh:** todas las formas van al elemento.

```consola
$ 42sh -c 'a=(1 dos); declare -n r=a[1] e=a[5]; [[ -v r ]] && echo sí; echo ${#r} ${e:=nuevo}'
sí
3 nuevo
```

### `local -an` sobre una referencia local


**bash:** fuera de una función, `declare -an r=x` sobre una referencia `r` no la sigue: `r` deja de ser una referencia y queda como el array `r=([0]="x")`. Dentro de una función, con una referencia local (`local -n m=a; local -an m=q`), da `reference variable cannot be an array` y aun así deja `m` como `declare -an m=()`: un array vacío que a la vez es referencia, el valor se pierde y el código de salida es 0.

**42sh:** hace lo mismo que fuera de una función: `m` deja de ser una referencia y queda como `m=([0]="q")`, sin error. Una variable que fuera array y referencia a la vez es justo lo que hacía caer a 42sh al liberarla (salió con AFL), así que no puede existir.

```consola
$ 42sh -c 'g(){ local -n m=a; local -an m=q; declare -p m; }; g'
declare -a m=([0]="q")
```

### Listas que pasan del índice máximo


**bash:** con un array que ya tiene el índice 9223372036854775807 (`LONG_MAX`), `b+=(z w)` desborda la cuenta del índice siguiente y guarda los elementos en índices negativos, `[-9223372036854775808]` y `[-9223372036854775807]`, que en un array indexado no deberían existir y que después no se pueden leer con un índice negativo normal.

**42sh:** la cuenta da la vuelta igual, pero un índice que queda negativo se avisa con `bad array subscript` y se salta, como un `[-5]=x` en la lista, y la orden sigue con los demás elementos.

```consola
$ 42sh -c 'b[9223372036854775807]=1; b+=(z); declare -p b'
42sh: line 1: b: bad array subscript
declare -a b=([9223372036854775807]="1")
```

### Variables dinámicas exportadas


**bash:** una variable dinámica exportada (`export SECONDS`, `export RANDOM`) pasa al entorno con el valor que tenía cuando se construyó la lista del entorno, que bash guarda y reutiliza mientras no cambie ninguna variable exportada. Dos órdenes seguidas pueden recibir el mismo `RANDOM`.

**42sh:** cada orden recibe el valor del momento, como el que daría `$SECONDS` o `$RANDOM` al leerla.

```consola-aprox
$ 42sh -c 'export RANDOM; env | grep RANDOM; env | grep RANDOM'
RANDOM=8121
RANDOM=30473
```

### `BASH_ARGV0` en el entorno


**bash:** asignar `BASH_ARGV0` cambia `$0`, pero el valor guardado de la variable solo se pone al día cuando se lee. Si está exportada, los comandos reciben el último valor leído, no el asignado: tras `export BASH_ARGV0; BASH_ARGV0=k`, `env` sigue mostrando el `$0` de antes.

**42sh:** la asignación guarda también el valor, así que el entorno de los comandos lleva el mismo que `$0` y que `$BASH_ARGV0`.

```consola
$ 42sh -c 'export BASH_ARGV0; BASH_ARGV0=k; env | grep ^BASH_ARGV0' x
BASH_ARGV0=k
```

### Asignar las variables de la pila y `GROUPS`


**bash:** el manual dice que asignar `FUNCNAME`, `BASH_ARGV`, `BASH_ARGC` o `GROUPS` no tiene efecto, y `BASH_SOURCE` y `BASH_LINENO` se comportan igual. Pero el código de salida depende de por dónde llegue la asignación: `x=v` y `x[i]=v` dan 0; `read`, `printf -v`, `mapfile`, `let` y `(( ))` dan 1 sin avisar; `for` da 1 sin ejecutar el cuerpo; `getopts` da 2; y `x=(...)`, `x+=(...)` o `${x:=v}` descartan la orden sin ningún mensaje, con el resto de la línea. `declare x=v` avisa `variable may not be assigned value` dentro de una función y fuera da 1 sin decir por qué. Con una lista, `declare -a x=(...)` dentro de una función avisa dos veces (con el nombre de la función delante y con el de `declare`), y `declare -g x=(...)` da 0.

**42sh:** aplica la regla del manual por todas las vías: la asignación no hace nada y el código es 0, también con una lista o con `${x:=v}`, y el script sigue. `declare` avisa siempre, una vez, dentro y fuera de una función. Un elemento de `FUNCNAME` no se borra con `unset 'FUNCNAME[0]'`, como no se asigna (bash vacía la variable). Lo demás es como en bash: `unset` avisa `cannot unset` salvo con `FUNCNAME` y `GROUPS`, que dejan de ser especiales, los elementos de `GROUPS` se borran, y con `readonly` asignarlas sí es el error de siempre.

```consola
$ 42sh -c 'read BASH_ARGV <<< x; echo "read: $?"; BASH_SOURCE=(a); echo "lista: $?"'
read: 0
lista: 0
```

### `export` de una asignación temporal


**bash:** `x=1 export x` deja `x` en el shell con el valor de la asignación, y lo mismo `readonly` y `declare -x` o `-r`. Hay tres casos que no siguen la regla. En `x=1 export x+=2`, el `+=` no ve la temporal y da `2`, mientras que `x=1 declare -x x+=2` da `12`. `x=1 declare -gx x` busca solo en las globales, no ve la temporal y deja `x` sin valor. Y en una función llamada con `x=1 f`, `local x` no crea una local: hace local la propia temporal, y un `export x` posterior la saca de la función, así que `x` sigue en el shell después de la llamada.

**42sh:** `+=` añade al valor temporal, como con `declare`, y `-g` se queda con el valor, como `export`. Una local se queda dentro de la función: toma el valor de la temporal, pero `export` la exporta solo a ella.

```consola
$ 42sh -c 'x=1 export x+=2; y=1 declare -gx y; f() { local z; export z; }; z=1 f; declare -p x y; echo "[$z]"'
declare -x x="12"
declare -x y="1"
[]
```

### Redirigir al descriptor del script


**bash:** lee los scripts por un descriptor que aparta al 255. Si el script redirige justo a ese número (`exec 255>f`), bash pierde la redirección: el 255 sigue siendo el propio script, abierto solo para leer, el fichero `f` se queda vacío y una copia del script se queda abierta en otro descriptor. Escribir en el 255 da `write error: Bad file descriptor`.

**42sh:** también lee el script por el 255, pero si el usuario redirige a ese número aparta antes su descriptor a otro y el 255 queda para el usuario, como con cualquier otro número. Lo mismo vale para los descriptores que guarda al redirigir un builtin o un grupo: duplicarlos (`cat <&10`) da `Bad file descriptor`, y nunca se pisan.

```consola
$ printf 'exec 255>f\necho hola >&255\ncat f\n' > s; 42sh s
hola
```

### Descriptores de las sustituciones de procesos


**bash:** el descriptor de `<(...)` o `>(...)` se cierra cuando se recoge al hijo, que puede ser después de terminar la orden. El número que sale (`/dev/fd/63` o `62`) y los descriptores abiertos en la orden siguiente dependen de cuándo termine el hijo.

**42sh:** lo cierra siempre al terminar la orden que lo creó (o la función o el bucle a los que se pasó). El primero es siempre `/dev/fd/63`.

### `extdebug`: saltar un comando de un pipeline


**bash:** con `extdebug`, si la trampa DEBUG no devuelve 0 el comando no se ejecuta. En un pipeline, el comando saltado no crea proceso y desaparece de `PIPESTATUS` (`echo x | cat` da un solo estado), y si es el último y la trampa ha creado un proceso (como un `(exit 1)`), bash espera al que no ha creado y avisa `wait_for: No record of process`.

**42sh:** el comando saltado tiene su proceso, que termina con 0 sin hacer nada, como si fuera `true`: el pipeline conserva sus elementos, `PIPESTATUS` tiene un estado por comando y no hay avisos.

```consola
$ 42sh -c 'shopt -s extdebug; trap "[[ \$BASH_COMMAND != cat ]] || (exit 1)" DEBUG; echo x | cat; echo "${PIPESTATUS[@]}"'
0 0
```

### Líneas de las órdenes de varias líneas


**bash:** una orden que ocupa varias líneas (una cadena entre comillas con saltos de línea, una línea partida con `\`) lleva casi siempre la línea donde acaba: `echo "a⏎b" $LINENO` en las líneas 1 y 2 da 2, y lo mismo los errores, la trampa ERR y `BASH_LINENO`. Pero no siempre: el número sale de cuánto ha leído su parser por adelantado, y después de algunos errores, como una expansión que falla en una orden partida con `\`, todos los números del resto del script salen desplazados.

**42sh:** una orden lleva siempre la línea donde empieza (`echo "a⏎b" $LINENO` da 1), y los números no se desplazan nunca. Con órdenes de una sola línea los dos dan lo mismo.

```
$ printf 'echo uno \\\n  $((1/0))\necho $LINENO\n' > f; bash f; 42sh f
f: line 1: 1/0: division by 0 (error token is "0")
2
f: line 1: 1/0: division by 0 (error token is "0")
3
```

### Fin de la entrada dentro de unas comillas


**bash:** si un script o `-c` acaba dentro de unas comillas (`"`, `'`, `` ` `` o `${`), avisa (`unexpected EOF while looking for matching`) pero no pone el código de un error de sintaxis: sale con el de la última orden, y solo si era 0 con 2. Tras `false` sale con 1 y tras una orden que no existe con 127, como si no hubiera error. Con `$(` o `{` sin cerrar, en cambio, sale con 2.

**42sh:** sale con 2, como con cualquier otro error de sintaxis.

## Mensajes y trazas

Mensajes de error con bytes sueltos, prefijos que cambian según cómo se invoque el shell o trazas que no enseñan lo que pasa. El formato es el de bash; solo cambia lo que en bash sale mal.

### Caracteres multibyte en las opciones no válidas


**bash:** al rechazar una opción que es un carácter multibyte, solo copia su primer byte, y el mensaje queda con un byte suelto: `cd: -\303: invalid option`.

**42sh:** muestra el carácter entero: `cd: -é: invalid option`.

### Mensajes de las opciones de arranque


**bash:** con `bash -o noexiste`, el mensaje repite el nombre del shell y cita una línea 0 que no existe: `bash: line 0: bash: noexiste: invalid option name`. Lo mismo con `-O`.

**42sh:** `42sh: noexiste: invalid option name` y `42sh: noexiste: invalid shell option name`. El código de salida es 2, como en bash.

### Nombre en los mensajes de -c y de la entrada estándar


**bash:** los errores de `bash -c` y de `bash < fichero` empiezan por `$0`, que es `argv[0]` tal como se escribió al invocarlo. Lanzado como `/usr/bin/bash` o `./bash`, el prefijo cambia: `/usr/bin/bash: line 1: ...`.

**42sh:** usa siempre `42sh`, se invoque como se invoque, para que los mensajes no dependan de la ruta. Si se le da un nombre a `-c` (`42sh -c 'orden' nombre`), usa ese nombre, como bash.

### `set -x` en `for` y `select`


**bash:** la cabecera de un `for` o un `select` se escribe como está en el script, sin expandir: `+ for x in $v`. En los comandos simples, en cambio, `set -x` escribe las palabras ya expandidas, y en `select` la cabecera sale una sola vez, antes del menú.

**42sh:** la cabecera se escribe con la lista ya expandida y entrecomillada como en los comandos simples, en cada vuelta: se ven los valores por los que pasa el bucle, que es para lo que sirve la traza. La traza va a la salida de errores y no la lee ningún script, así que no cambia nada de lo que funciona en bash.

```consola
$ 42sh -c 'v="a b"; set -x; for x in $v; do :; done'
+ for x in a b
+ :
+ for x in a b
+ :
```

## Editor de línea, historial y modo interactivo

El editor de línea de 42sh es propio, no readline, y el historial también. Las teclas y su comportamiento son los de bash; estas son las diferencias, casi todas en situaciones donde readline deja la pantalla o el fichero de historial en mal estado.

### Palabras con caracteres no ASCII en el modo vi


**bash:** readline clasifica los caracteres de las palabras byte a byte, y lo que no es ASCII no cuenta como letra. En `añó`, la palabra para `w`, `e`, `b`, `cw` y `dw` es solo la `a`: `cw` sobre `añó` deja `XXñó`.

**42sh:** los caracteres no ASCII cuentan como letras, así que `añó` es una sola palabra y `cw` la cambia entera: `XX`. Los movimientos y los operadores avanzan por caracteres, no por bytes.

### Inicio y Fin en cualquier terminal


**bash:** readline reconoce `Inicio` y `Fin` por las secuencias del terminfo y unas pocas fijas, así que según el terminal alguna se escapa (con `TERM=xterm`, la `ESC[7~` de rxvt escribe `~`), y en el modo comando de vi `ESC[1~` y `ESC[4~` se leen como órdenes sueltas: el `~` cambia mayúsculas y minúsculas.

**42sh:** las secuencias de `Inicio` y `Fin` de todos los terminales conocidos (`ESC[H`, `ESC O H`, `ESC[1~`, `ESC[7~` y sus parejas de `Fin`) y las del terminfo funcionan en emacs y en los dos modos de vi.

### Cambio de tamaño del terminal


**bash:** readline repinta la línea en cada `SIGWINCH` y sube siempre las filas que ocupaba la línea con el ancho viejo. En los terminales que recolocan el texto al cambiar el ancho (Windows Terminal, VTE, kitty), la línea ya ocupa otras filas, así que al arrastrar el borde de la ventana quedan restos y el prompt repetido, uno por cada repintado intermedio.

**42sh:** espera a que pasen 100 ms sin otro `SIGWINCH` y repinta una sola vez. Antes de subir pregunta al terminal la posición del cursor (`ESC[6n`). Si el terminal no ha recolocado el texto, el cursor sigue en su columna. Si lo ha recolocado, está donde lo pondría la línea partida con el ancho nuevo. Así sabe cuántas filas tiene que subir, y nunca más de las que hay en pantalla por encima del cursor. Si el terminal no contesta, o los dos casos dan la misma columna, sube lo menor de las dos cuentas: puede dejar algún resto, pero nunca borra lo que había encima de la línea. Lo prueban `redimensionar`, `redimensionar_recolocando` y `redimensionar_arrastrando` en `tests/editor/run.py`, con un emulador que recoloca el texto como Windows Terminal.

### Avisos inmediatos de los trabajos con `set -b`


**bash:** con `set -b`, cuando termina un trabajo en segundo plano mientras se edita la línea, escribe el aviso pegado detrás del prompt y no lo vuelve a pintar: la pantalla queda `$ [1]+  Done  sleep 1` y lo que se escribe después sale detrás del aviso, sin prompt.

**42sh:** cierra la línea que se está editando, escribe el aviso en la suya y vuelve a pintar el prompt con lo que ya estaba escrito y el cursor en su sitio. Sin `set -b`, el aviso sale antes del siguiente prompt, como en bash.

```
42sh> sleep 1 &
[1] 4242
42sh> echo a
[1]+  Done                    sleep 1
42sh> echo a
```

### Opciones propias del editor


**bash:** `set -o` y `shopt` solo tienen las opciones de bash; las de readline van aparte, en `bind` y en `~/.inputrc`.

**42sh:** el editor tiene tres opciones más en `set -o`: `hide_ctrl_chars` (no escribir `^C` al cortar una línea), `multiwidth_chars` (calcular el ancho de los caracteres anchos y combinados) y `system_clipboard` (mandar lo cortado y lo copiado al portapapeles del sistema). Salen al final de `set -o` y de `set +o`, y lo que escribe `set +o` se relee igual. Todas las demás opciones de bash existen con su nombre, su orden y su valor por defecto, y fuera de un terminal se listan con el formato de bash; en un terminal, con colores.

```consola
$ 42sh -c 'set +o' | tail -4
set +o xtrace
set +o hide_ctrl_chars
set -o multiwidth_chars
set +o system_clipboard
```

Como bash no las conoce, no salen en `SHELLOPTS`: un bash que herede `SHELLOPTS` exportada las rechazaría con `invalid option name`.

### Copiar sin borrar y el portapapeles del sistema


**bash:** readline solo copia al anillo de cortes borrando: `Ctrl+K`, `Ctrl+W` y compañía. `copy-region-as-kill` existe, pero no tiene ninguna tecla asignada, y lo cortado no sale del shell.

**42sh:** `Alt+W` copia sin borrar lo que hay entre la marca (`Ctrl+Espacio`) y el cursor, o la línea entera si no se ha puesto marca. Cada copia es una entrada nueva del anillo, aunque siga a un corte. Con `set -o system_clipboard` (desactivada por defecto), cada corte y cada copia van también al portapapeles del sistema con la secuencia OSC 52, que entienden xterm, Windows Terminal, kitty y tmux: lo cortado en la shell se pega en cualquier otro programa. Como las demás opciones del editor, no sale en `SHELLOPTS`.

```
42sh> echo uno dos tres        ← Alt+W y Ctrl+Y
42sh> echo uno dos tresecho uno dos tres
```

### Historial con varias sesiones abiertas


**bash:** sin `histappend`, cada sesión que sale reescribe el fichero con su propia lista, y se pierde lo que hubieran guardado las demás. Con `histappend` añade al final, pero cuenta las líneas del fichero para saber qué es nuevo: si otra sesión lo ha recortado o escrito entretanto, `history -a` repite entradas y `history -n` se salta otras. Escribe sin bloqueo, así que dos sesiones que salen a la vez pueden intercalar o perder líneas, y una orden de varias líneas sin marcas de tiempo vuelve partida en varias.

**42sh:** el fichero se escribe bajo `flock` y se reemplaza de forma atómica (un temporal en el mismo directorio y `rename`), así que un corte o un disco lleno dejan el fichero de antes. Al salir y con `history -a`, lo nuevo de la sesión se mezcla con lo que el fichero tenga en ese momento, ordenado por marca de tiempo, y el recorte a `HISTFILESIZE` quita lo más antiguo de todas las sesiones; con `erasedups` se quitan los duplicados de todas. `history -n` trae justo las entradas que el fichero no tenía la última vez que se leyó o escribió. Cada entrada guarda su longitud, así que las de varias líneas vuelven enteras. También lee el formato de bash (`#marca` y una orden por línea).

```
$ 42sh                  # dos sesiones a la vez
42sh> echo a1           # sesión 1
42sh> echo b1           # sesión 2
42sh> history -a        # sesión 1
42sh> history -n        # sesión 2: trae echo a1 y history -a
```

Al salir de las dos, el fichero tiene las órdenes de ambas, cada una una sola vez. Como en bash, tras `history -c` o `history -d` y sin `histappend`, el fichero queda al salir como la lista.

### Índices de varias líneas en el historial


**bash:** un índice de asignación puede ocupar varias líneas (`a[1⏎+ 1]=x`), pero el historial guarda las líneas unidas con `; ` como si fueran órdenes distintas: `a[1; + 1]=x`. Repetir esa entrada (`!!`, flecha arriba) ejecuta otra cosa, con el `;` dentro del índice.

**42sh:** el índice es parte de la palabra, como unas comillas, y la entrada conserva el salto de línea: `a[1⏎+ 1]=x`, que al repetirse hace lo mismo. Dentro de una lista (`b=([2⏎]=y)`) bash une con un espacio, que también vale; 42sh guarda el salto de línea.

### El historial con `-i` y un script


**bash:** `bash -i script` guarda en `~/.bash_history` cada línea del script, como si se hubieran escrito a mano, y expande `!` en ellas. Con `bash -ic`, el historial está activado (`set -o history`, `$-` lleva `H`) pero no guarda nada.

**42sh:** con `-i` y `-c` o un script, el shell es interactivo en todo lo demás (fichero de arranque, alias, `PS1`, señales, control de trabajos, mensajes), pero el historial solo lo usa el modo interactivo que lee órdenes: no se guardan las líneas del script ni se expande `!`, y `history` y `histexpand` siguen desactivadas.

### Modo interactivo sin terminal


**bash:** con `-i` y la entrada de un fichero o de una tubería (`bash -i < fichero`), pasa la entrada por readline como si se tecleara: un tabulador completa nombres (`echo a⇥` puede acabar en `echo a.out`), Ctrl+A mueve el cursor, y cada línea se escribe detrás del prompt en la salida de errores, con las secuencias de control del terminal. Con `--noediting` no.

**42sh:** sin terminal lee las líneas tal cual, como `bash --noediting`: los caracteres de control del fichero llegan a la orden sin hacer nada, y en la salida de errores solo salen los prompts.

## Autocompletado

Sin las especificaciones de `complete` que trae el paquete bash-completion, el Tab de bash completa casi siempre nombres de ficheros, y en algunos casos reescribe mal la línea o tarda. Con una especificación de `complete`, 42sh hace lo mismo que bash.

### Tab con la línea vacía y un PATH lento


**bash:** con la línea vacía, Tab busca todas las órdenes de todos los directorios del `PATH` cada vez, con un `stat` por fichero, y no lee el teclado hasta acabar. En WSL, con las carpetas de Windows en el `PATH`, son unos 20 segundos sin poder escribir. Pasa en cada Tab.

**42sh:** lo leído de cada directorio del `PATH` se guarda mientras no cambie su fecha de modificación, y el permiso de ejecución se mira en el mismo `stat`, sin otra llamada. Con el mismo `PATH`, el primer Tab tarda unos 3 segundos y los siguientes son inmediatos. Si llega una tecla mientras busca (pasado un cuarto de segundo), deja la búsqueda y atiende la tecla al momento.

### Autocompletado según la orden


**bash:** sin especificaciones de `complete` (las que trae el paquete bash-completion), Tab completa nombres de ficheros en cualquier argumento: `cd ` lista también los ficheros, y `unset `, `alias `, `help ` o `shopt ` no saben qué esperan.

**42sh:** sin especificación, algunos builtins completan lo que esperan: `cd` y `pushd` solo directorios; `unset`, `export`, `readonly`, `declare`, `typeset` y `local` nombres de variables; `alias` y `unalias` alias; `help`, `enable` y `builtin` builtins; `type`, `command` y `hash` órdenes; `shopt` sus opciones, `set -o` las de `set`, y un `-` en cualquier builtin sus opciones. Con una especificación de `complete` para la orden, manda la especificación, como en bash.

### El segundo Tab tras completar una parte


**bash:** si un Tab completa solo una parte (`ls x` → `ls xa`, con `xa1.c` y `xa2.c`), el siguiente vuelve a completar, no cambia nada y pita; hay que pulsar un tercero para ver la lista.

**42sh:** el segundo Tab ya lista las opciones.

### El nombre de la orden detrás de una redirección o de una asignación


**bash:** al completar, decide si una palabra es el nombre de una orden por el carácter que tiene delante. Detrás de una redirección no lo es: `>f ec` + Tab no completa `echo`, y `>f ` + Tab lista ficheros. Detrás de una asignación, `x=1 ec` + Tab sí completa `echo`, pero `x=1 ` + Tab lista ficheros, y con `no_empty_cmd_completion` los sigue listando.

**42sh:** la palabra que sigue a las redirecciones y asignaciones del principio es el nombre de la orden, como al ejecutarla: se completan órdenes, también con la palabra vacía, y con `no_empty_cmd_completion` no se completa nada.

### Comillas de la palabra al completar un directorio


**bash:** al completar una ruta que empieza por una variable entre comillas, como `ls "$D"/su` + Tab, reescribe la palabra sin las comillas: `ls $D/sub/`. Si `$D` tiene espacios, la orden ya no hace lo que se había escrito.

**42sh:** deja la palabra como estaba escrita y añade lo completado: `ls "$D"/sub/`.

### `direxpand` y `dirspell` con una sustitución de órdenes


**bash:** con `direxpand` y `dirspell` activadas, Tab en `ls $(echo docs)/no` deja la línea como `ls $(echo /ruta/docs/notas/`: mete el directorio corregido dentro de la sustitución y se pierde el `)`.

**42sh:** las sustituciones de órdenes no se ejecutan al completar, como en bash, así que el directorio no se sabe y la línea se queda como estaba.

### `hostcomplete` y los ficheros con `@`


**bash:** con `hostcomplete` (activada por defecto), la `@` separa palabras al completar: en `ls u@lo_` + Tab solo busca máquinas que empiecen por `lo_` y, si no hay ninguna, ficheros que empiecen por `@lo_`. El fichero `u@lo_file` no se completa nunca.

**42sh:** busca las máquinas igual, y si no hay ninguna completa la palabra entera: `ls u\@lo_file`.

### `progcomp_alias` con un alias que empieza por su nombre


**bash:** con `progcomp_alias`, si una orden sin especificación de `complete` es un alias, busca la de la primera palabra de su valor, y si esa también es un alias, sigue. Con un alias como `alias ls='ls -F'`, la primera palabra vuelve a ser el mismo alias: da 32 vueltas y escribe `warning: programmable_completion: ls: possible retry loop` en mitad de la línea que se edita.

**42sh:** si la primera palabra del valor es el propio alias, deja de buscar en ese momento, sin aviso, y la palabra se completa como siempre. Los alias encadenados (`a2` → `al` → `real`) funcionan como en bash.

### Una orden que se llama como un directorio del directorio actual


**bash:** al completar el nombre de una orden, readline mira si en el directorio actual hay un directorio con ese nombre: si lo hay, en la lista sale con `/` (`unalias/` si existe `./unalias`, y `./` para el builtin `.`), y al completarla no pone el espacio detrás.

**42sh:** las órdenes se listan y se completan igual haya o no un directorio con su nombre. Los directorios del directorio actual solo se ofrecen, como en bash, si no hay ninguna orden.

### Columnas al listar opciones


**bash:** readline calcula el ancho de las columnas sin la `/` que añade a los directorios, así que detrás de un directorio queda un espacio menos que detrás de un fichero (`unalias/ uname`).

**42sh:** cuenta la `/`, y entre columnas quedan siempre al menos dos espacios.

## Arranque y shell restringido

Opciones de la línea de órdenes y el modo restringido.

### `-O extdebug` al arrancar


**bash:** `-O extdebug` en la línea de órdenes equivale a `--debugger`: carga el perfil del depurador bashdb y, si no está instalado, avisa `cannot start debugger; debugging mode disabled` y deja la opción desactivada.

**42sh:** no hay depurador que cargar, así que `-O extdebug` activa la opción como `shopt -s extdebug` (con `set -E` y `set -T`), y `BASH_ARGV` empieza con los argumentos del shell.

```consola
$ 42sh -O extdebug -c 'f(){ echo "${BASH_ARGV[@]}"; }; f a' x y z
a z y
```

### `set -r` con `-c`


**bash:** `set -r` pone de solo lectura `PATH`, `SHELL`, `ENV`, `BASH_ENV` y `HISTFILE` en un script, por la entrada estándar o en modo interactivo, pero no en `bash -c 'set -r; ...'`: ahí las demás restricciones sí valen, y esas variables se pueden seguir cambiando, con lo que `PATH=/otro/sitio` deja ejecutar cualquier cosa.

**42sh:** `set -r` hace lo mismo en todos los modos.

### El nombre del shell restringido


**bash:** se restringe al invocarlo como `rbash`.

**42sh:** se restringe al invocarlo como `r42sh`, su nombre con una `r` delante, como `rbash`; también como shell de login (`-r42sh`).

## Donde POSIX y bash no coinciden

En casi todo, bash cumple POSIX o el estándar deja elegir, y 42sh sigue a bash. En estos pocos casos bash se aparta de lo que POSIX exige, también con `--posix`, y 42sh sigue a POSIX. La batería POSIX de yash (`tests/*-p.tst` de su repositorio) los prueba.

### `umask` con la gramática de modos de POSIX


**bash:** solo admite una acción por cláusula y sin copias de permisos: `umask u=r+w`, `umask g=u` o `umask o+rwx-u` dan `invalid symbolic mode character` y no cambian la máscara. POSIX define el modo de `umask` como el de `chmod`, que sí los admite, y la batería POSIX de yash los prueba.

**42sh:** cada cláusula lleva una o más acciones (`u=r+w` es `u=r` y luego `u+w`), y la lista de permisos de una acción puede ser una copia de los que tiene ahora otra clase: `g=u`, `og=u`, `o+rwx-u`. Lo que bash admite sale igual. Con una coma al final (`umask u=r,`), bash escribe un byte nulo en el mensaje y 42sh no escribe nada entre las comillas.

```consola
$ 42sh -c 'umask 077; umask u=r+w,g=u; umask -S'
u=rw,g=rw,o=
```

### SIGQUIT en un shell no interactivo


**bash:** un bash no interactivo ignora SIGQUIT en su propio proceso, también con `--posix`: un script no se puede cortar con Ctrl+\, y `bash -c 'kill -QUIT $$; echo sigue'` escribe `sigue`. Sus comandos y sus subshells sí reciben la acción por defecto.

**42sh:** como pide POSIX, y como dash, ksh, zsh o yash, un shell no interactivo tiene la acción por defecto de SIGQUIT: termina, con un core si el límite lo permite. El interactivo la ignora, como bash. La batería POSIX de yash prueba los dos casos.

### SIGINT y SIGQUIT en una lista en segundo plano


**bash:** sin control de trabajos (en un script), un comando simple en segundo plano (`cmd &`) ignora SIGINT y SIGQUIT, pero en una lista (`{ cmd; } &` o `( cmd ) &`) sus comandos reciben la acción por defecto: un Ctrl+C en el terminal mata el `cmd` de la lista, que está en el mismo grupo de procesos que el script.

**42sh:** como pide POSIX, todo lo que va dentro de una lista en segundo plano ignora SIGINT y SIGQUIT, sus comandos incluidos, salvo que la lista cambie la trampa de la señal (`{ trap - INT; cmd; } &`).

## Ausencias

Lo que bash tiene y 42sh no, a propósito.

### `bind`

**bash:** `bind` cambia los atajos de readline y lee `~/.inputrc`.

**42sh:** el editor de línea es propio y sus teclas están fijas en el código de cada modo (emacs, vi y tonto), sin mapas de teclas que se puedan cambiar; hacerlos sería reescribir la entrada de los tres modos. Por eso no hay `bind`, ni la acción `binding` de `compgen` y `complete`, que no genera nada, ni `READLINE_LINE`, `READLINE_POINT`, `READLINE_MARK` y `READLINE_ARGUMENT`, que solo existen mientras se ejecuta una orden de `bind -x`: si se asignan, son variables normales. Las opciones del editor que sí se pueden cambiar están en `set -o` (ver *Opciones propias del editor*).

### `enable -f` y `enable -d`

**bash:** `enable -f fichero nombre` carga un builtin de una biblioteca compartida escrita para bash (con la API de `loadables`), y `enable -d` lo quita.

**42sh:** los builtins de bash cargables dependen de sus estructuras internas, así que no podrían funcionar con 42sh. `enable` no acepta `-f` ni `-d` (opción no válida) y su ayuda no las nombra. Por lo mismo no existe `BASH_LOADABLES_PATH`, que es donde `enable -f` busca las bibliotecas: si se asigna, es una variable normal.

### `BASH`, `BASH_VERSION` y `BASH_VERSINFO`

**bash:** `BASH` es la ruta del binario, `BASH_VERSION` la versión (`5.2.21(1)-release`) y `BASH_VERSINFO` un array de solo lectura con sus partes y `MACHTYPE`. Siempre existen, aunque vengan otras del entorno.

**42sh:** no las crea. Con ellas, 42sh se presentaría como bash: `/etc/profile` carga `/etc/bash.bashrc` si `BASH` existe, y muchos scripts miran `BASH_VERSION` o `BASH_VERSINFO` para decidir si pueden usar lo propio de una versión de bash, que 42sh no tiene por qué tener igual. Las del entorno se quedan como cualquier otra variable. Sus equivalentes son `SH42` (la ruta del binario, calculada como la de `BASH`: absoluta, o buscada en el `PATH`), `SH42_VERSION` (`1.0`) y `SH42_VERSINFO` (`1`, `0`, `0`, `1`, `release` y `MACHTYPE`, de solo lectura), con el mismo comportamiento que las de bash: siempre toman el valor de 42sh, y las dos primeras se pueden asignar y borrar.

```consola
$ 42sh -c 'echo "[$BASH_VERSION] $SH42_VERSION ${SH42_VERSINFO[4]}"'
[] 1.0 release
```

