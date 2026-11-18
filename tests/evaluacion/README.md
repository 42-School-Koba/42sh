# Ensayo de la evaluación

Cómo lanzar 42sh para ensayar la defensa, cómo leer valgrind y lo que conviene saber explicar. Las pruebas, para copiar y pegar, están en `hoja.md`: una hoja supuesta a partir de las dos antiguas de la intra (la básica y la modular, cuyas pruebas recoge entera) y del enunciado 5.0, que es lo único que obliga.

Lo que se puede comparar con bash está además en los tests (`make test`): `tests/shell/casos/basicos.txt`, `redirecciones.txt`, `builtins.txt` y `modulos.txt`, y la sintaxis en `tests/parser/casos/evaluacion.txt`. `make test_editor` y `make test_jobs` cubren el editor y los trabajos. Lo que queda para el ensayo es lo que solo se ve en un terminal real: teclas, programas interactivos y valgrind.

## Preparación

```bash
make
tests/evaluacion/lanzar.sh                       # 42sh bajo valgrind, con programas.supp
SIN_SUPRESIONES=1 tests/evaluacion/lanzar.sh     # el mismo valgrind, sin supresiones
SIN_VALGRIND=1 tests/evaluacion/lanzar.sh        # sin valgrind: para emacs y vim, que bajo valgrind van muy lentos
```

`lanzar.sh` usa `HOME=/tmp/42sh-evaluacion`, que se conserva entre sesiones para probar que el historial sobrevive a un reinicio. Empieza en `$HOME/trabajo`, donde las pruebas crean sus ficheros. Dentro de 42sh, `$EVAL` es esta carpeta.

**Memoria.** La hoja básica solo pide vigilar la memoria con `top`: con `top -p "$(pgrep -n 42sh)"` en otro terminal, la memoria de 42sh no tiene que crecer de una orden a otra. La modular usa valgrind, y `lanzar.sh` lo lanza con las opciones más duras, `--leak-check=full --show-leak-kinds=all --track-fds=yes --trace-children=yes`.

**Cómo leer valgrind.**
- Con `--trace-children=yes` valgrind vigila también los programas que lanza 42sh (`ls`, `sort`, `emacs`...) y avisa de sus fugas, que no son nuestras. `lanzar.sh` las suprime con `programas.supp` (todo lo de `/usr/bin`, `/usr/sbin`, `/bin` y `/sbin`: con `PATH=/bin:/usr/bin`, como en las hojas, valgrind los nombra `/bin/ls`), como `tests/valgrind/leaks` (`make leaks`), así que cualquier fuga que salga es de 42sh.
- Con valgrind 3.18 (el de Ubuntu 22.04) y un clang 14 o posterior, la información de depuración tiene que ser DWARF 4: el Makefile compila con `-gdwarf-4`. Con el DWARF 5 que clang usa por defecto, ese valgrind abandona al arrancar con `Possibly corrupted debuginfo file`. Probado en un Ubuntu 22.04 (clang 14, glibc 2.35, valgrind 3.18.1): compila sin avisos y las baterías salen limpias.
- Valgrind 3.21 añadió comprobaciones de `aligned_alloc` y de `realloc` con tamaño 0, que hacen saltar a `cat` (`Invalid size value: 131073 alignment value: 4096`). También las suprime `programas.supp`; un valgrind anterior no conoce esos tipos y no arranca con ese fichero, así que con él hay que quitar esas entradas. Sin supresiones, el evaluador las verá con cualquier `cat` de un pipe: son de `cat`.
- Bajo valgrind, los mensajes de los programas empiezan por su ruta (`/usr/bin/ls: cannot access...`): valgrind les cambia `argv[0]` por la ruta completa al seguirlos. Con bash pasa igual, y sin valgrind sale `ls:`.
- Los descriptores abiertos no se pueden suprimir. Al salir de un programa, valgrind lista los que ese programa no cerró. Si las pilas son de `/usr/bin/emacs-nox` u otro programa, son suyos. `base64 /dev/urandom` deja abierto `/dev/urandom` porque muere por SIGPIPE cuando `head` ya tiene sus 1000 bytes.
- Un descriptor que 42sh dejara pasar a un hijo aparecería como `<inherited from parent>`. Del 3 al 9 solo puede ser uno que pidió el usuario (`cat 4<fichero`), que bash pasa igual. Al salir con `exit`, 42sh no debe tener más que 0, 1 y 2.
- El evaluador lanzará valgrind sin supresiones: conviene saber explicarle que esas fugas y descriptores son de `ls` o `emacs`, no del shell.

## Lo que conviene saber explicar

- **`Ctrl+Z` no funciona con `valgrind --trace-children=yes`**, ni en 42sh ni en bash: valgrind recibe el SIGTSTP de un programa que vigila y no lo detiene. Sin `--trace-children`, o sin valgrind, funciona. Si el evaluador lo prueba con valgrind, se puede enseñar que bash hace lo mismo (`valgrind --trace-children=yes bash`, `sleep 30` y `Ctrl+Z`). Un `kill -STOP PID` desde otro terminal sí lo detiene, y 42sh da el aviso `Stopped`. Por lo mismo, bajo valgrind `emacs -nw &` sale `Running` en vez de `Stopped`, y hay que traerlo con `fg` para salir de él.
- **emacs en segundo plano, una orden cada vez.** Pegadas de golpe, emacs no llega a detenerse antes del `jobs` y la pantalla se queda vacía hasta la siguiente orden; bash hace lo mismo.
- **`mkdir test ; cd test ; ls -a ; ls | cat | wc -c > fifi ; cat fifi` da 5**: `fifi` y el salto de línea, porque `wc` crea `fifi` antes de que `ls` mire la carpeta. Es una carrera entre los procesos del pipe, igual que en bash; en la práctica la gana `wc` (30 de 30 intentos, en 42sh y en bash).
- **Tabuladores.** `Tab` completa, como en bash: un tabulador de verdad se escribe con `Ctrl+V Tab` (en emacs y en el modo inserción de vi), o se pega.
- **`Inicio` y `Fin`** funcionan con todas las secuencias que mandan los terminales: `ESC[H`/`ESC[F` (VS Code, GNOME Terminal, iTerm2), `ESC O H`/`ESC O F` (teclado en modo aplicación), `ESC[1~`/`ESC[4~` (tmux, screen, consola de Linux), `ESC[7~`/`ESC[8~` (rxvt) y las del terminfo del terminal, en emacs y en vi.
- **Pegar.** Lo pegado entra entero en la línea, con sus saltos de línea, y no se ejecuta hasta pulsar Enter, como en bash 5.2. Si lo copiado acaba en un salto de línea, queda una línea vacía debajo.
- **`fc` y emacs, mejor sin valgrind**: bajo valgrind, vim y emacs van muy lentos.
- **Señales.** `senales.sh` no prueba SYS ni RTMAX: bajo valgrind fallan en el propio valgrind. Sin valgrind se prueban a mano (`sh -c 'kill -s SYS $$'`).
- **Lo que va más allá** del enunciado está en `docs/manual/paginas/mejoras.md`: arrays y asociativos, `[[ ]]` con `=~`, extglob y globstar, `select`, `coproc`, `trap`, `time`, `declare`, `printf -v` y las opciones del editor de `set -o`.
