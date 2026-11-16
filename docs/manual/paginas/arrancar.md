# Arrancar

42sh se puede usar de cuatro maneras. El shell decide cuál por los argumentos y por si la entrada es un terminal.

| Cómo se lanza | Qué hace |
| --- | --- |
| `42sh` | Con la entrada en un terminal, **modo interactivo**: prompt, editor de línea, historial y control de trabajos |
| `42sh -c 'orden'` | Ejecuta la orden y sale |
| `42sh script [args]` | Lee las órdenes del fichero; `$1`, `$2`... son los argumentos |
| `42sh < script` | Lee las órdenes de la entrada estándar, sin prompt |

```consola
$ printf 'echo "$0 recibe $# argumentos: $*"\n' > saludo.sh
$ 42sh saludo.sh uno dos
saludo.sh recibe 2 argumentos: uno dos
$ 42sh -c 'echo "$0 y $1"' nombre primero
nombre y primero
$ echo 'echo desde la entrada' | 42sh
desde la entrada
```

Con `-c`, el primer argumento después de la orden es `$0` y el resto son `$1`, `$2`..., como en bash.

## Opciones

Las opciones de una letra son las de `set` (ver [Opciones](opciones.md)), que también se pueden dar al arrancar, más unas pocas que solo valen ahí.

| Opción | Qué hace |
| --- | --- |
| `-c orden` | Ejecuta la orden |
| `-i` | Modo interactivo aunque la entrada no sea un terminal |
| `-l`, `--login` | Shell de login: lee los ficheros de login |
| `-s` | Lee las órdenes de la entrada estándar; los argumentos van a `$1`, `$2`... |
| `-r`, `--restricted` | Modo restringido |
| `-o opción`, `-O opción` | Activa una opción de `set -o` o de `shopt` (`+o` y `+O` la desactivan) |
| `-D`, `--dump-strings` | Escribe las cadenas `$"..."` del script en vez de ejecutarlo |
| `--noediting` | Sin editor de línea en modo interactivo |
| `--norc`, `--rcfile fichero` | No leer `~/.42shrc`, o leer otro fichero en su lugar |
| `--noprofile` | No leer los ficheros de login |
| `--posix` | Modo POSIX, como `set -o posix` |
| `--pretty-print` | Escribe el script ordenado e indentado, sin ejecutarlo |
| `--help`, `--version` | La ayuda y la versión |

```consola
$ 42sh -O extglob -c 'shopt extglob'
extglob        	on
```

## Ficheros de arranque

Funcionan como los de bash, con el nombre de 42sh:

- **Modo interactivo**: `~/.42shrc`. Es el sitio para los alias, las funciones, el prompt y las opciones del editor.
- **Shell de login** (`42sh -l` o con `-` delante del nombre, como lo lanza `login`): `/etc/profile` y después el primero que exista de `~/.42sh_profile`, `~/.42sh_login` y `~/.profile`. Al salir, `~/.42sh_logout`.
- **Script o `-c`**: el fichero que diga `BASH_ENV`, si tiene valor.
- **Modo POSIX interactivo**: el fichero que diga `ENV`.

```text
# ~/.42shrc de ejemplo
alias ll='ls -l'
set -o vi
HISTSIZE=5000
PS1='\w \$ '
```

## Al salir

El código de salida del shell es el de la última orden, o el que se da a `exit`. Como en bash, se queda con los 8 bits de abajo (`exit 300` sale con 44), y una orden que no se encuentra da 127.

```consola
$ 42sh -c 'exit 300'; echo $?
44
$ 42sh noexiste; echo $?
42sh: noexiste: No such file or directory
127
```

En modo interactivo, ++ctrl+d++ en una línea vacía sale del shell. Si quedan trabajos detenidos, avisa la primera vez (`There are stopped jobs.`) y sale a la segunda. Con `set -o ignoreeof`, ++ctrl+d++ no sale: hay que escribir `exit`.

## Modo restringido

Con `-r`, o si se lanza con el nombre `r42sh`, el shell no deja salir del entorno que se le ha preparado: no se puede cambiar de directorio, ni cambiar `PATH`, `SHELL`, `ENV`, `BASH_ENV` o `HISTFILE`, ni ejecutar órdenes con `/` en el nombre, ni redirigir la salida a ficheros.

```consola
$ 42sh -r -c 'cd /tmp'
42sh: line 1: cd: restricted
```
