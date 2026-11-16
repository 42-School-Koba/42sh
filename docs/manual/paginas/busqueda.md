# Búsqueda de órdenes

Para ejecutar una orden, 42sh busca su nombre en este orden:

1. Si contiene una `/`, es la ruta de un programa y no se busca.
2. Una **función** con ese nombre.
3. Un **builtin**, una orden que el shell hace por sí mismo, como `cd` o `echo`.
4. Un **programa** en los directorios de `PATH`, en orden.

Antes de todo, al leer la línea, se han sustituido los alias y se han reconocido las palabras reservadas, como `if` o `while`. `type` dice qué es cada nombre:

```consola
$ ll() { ls -l; }; alias la='ls -a'
$ type la ll cd if ls
la is aliased to `ls -a'
ll is a function
ll () 
{ 
    ls -l
}
cd is a shell builtin
if is a shell keyword
ls is /usr/bin/ls
$ type -t la ll cd if ls
alias
function
builtin
keyword
file
```

`command orden` se salta las funciones y los alias, y `builtin orden` va directo al builtin: así una función llamada `cd` puede usar el `cd` de verdad. `enable -n nombre` desactiva un builtin, para que se use el programa del mismo nombre.

## La tabla hash

Cada vez que encuentra un programa en el `PATH`, 42sh guarda su ruta en una tabla, para no volver a recorrer los directorios la vez siguiente. `hash` muestra la tabla con las veces que se ha usado cada entrada.

```consola
$ hash -r; ls > /dev/null; ls > /dev/null; cat /dev/null
$ hash
hits	command
   2	/usr/bin/ls
   1	/usr/bin/cat
$ hash -t ls; hash -d ls; hash -l
/usr/bin/ls
builtin hash -p /usr/bin/cat cat
```

| Orden | Qué hace |
| --- | --- |
| `hash nombre` | Busca el programa y lo guarda, sin ejecutarlo |
| `hash -r` | Vacía la tabla; asignar `PATH` también la vacía |
| `hash -d nombre`, `hash -t nombre` | Quita una entrada, muestra su ruta |
| `hash -p ruta nombre` | Guarda una ruta a mano |
| `hash -l` | Lista la tabla como órdenes que la vuelven a crear |

Si un programa cambia de sitio, la ruta guardada deja de valer: 42sh lo nota al ejecutarlo y lo vuelve a buscar. Con `shopt -s checkhash`, lo comprueba antes. `set +h` (`set +o hashall`) desactiva la tabla.

## Si no se encuentra

Si el nombre no está en ningún sitio, el código es 127 y sale `command not found`. Antes, si existe una función llamada `command_not_found_handle`, se la llama con la orden y sus argumentos, y su código es el de la orden.

```consola
$ noexiste
42sh: noexiste: command not found
$ command_not_found_handle() { echo "No conozco '$1'"; return 127; }
$ noexiste uno
No conozco 'noexiste'
```

`EXECIGNORE` es una lista de patrones de rutas de programas que la búsqueda no tiene en cuenta.
