# Referencias

## bash y POSIX

- [Bash Reference Manual](https://www.gnu.org/software/bash/manual/bash.html): la referencia de comportamiento de 42sh.
- [Código de bash](https://github.com/tianon/mirror-bash/tree/master) (espejo en GitHub): la referencia cuando el manual no basta. Los comentarios de 42sh nombran la función de bash que imitan.
- [GNU Readline](https://tiswww.case.edu/php/chet/readline/readline.html) y [GNU History](https://tiswww.case.edu/php/chet/readline/history.html): las teclas del editor y la expansión del historial.
- [POSIX: Shell Command Language](https://pubs.opengroup.org/onlinepubs/9799919799/utilities/V3_chap02.html): el estándar.

## Terminal

- [terminfo(5)](https://man7.org/linux/man-pages/man5/terminfo.5.html) y [term(5)](https://man7.org/linux/man-pages/man5/term.5.html): las capacidades del terminal y el formato de la base de datos que lee 42sh.
- [XTerm Control Sequences](https://invisible-island.net/xterm/ctlseqs/ctlseqs.html): las secuencias de escape, el pegado entre corchetes y OSC 52.
- [The TTY demystified](https://www.linusakesson.net/programming/tty/): grupos de procesos, sesiones y el terminal.

## Guías

- [Bash cheatsheet](https://devhints.io/bash).
- [Redirecciones explicadas](https://catonmat.net/bash-one-liners-explained-part-three).

## En este repositorio

| Fichero | Qué es |
| --- | --- |
| `docs/42sh 5.0.pdf` | El enunciado |
| `docs/Mejoras.md` | Las mejoras sobre bash, con más detalle técnico; es la fuente del capítulo [Mejoras sobre bash](mejoras.md) |
| `docs/evaluacion/` | La hoja de evaluación supuesta, con las pruebas para copiar y pegar, y el ensayo de la defensa |
| `tests/README.md` | Las baterías de pruebas |
| `docs/manual/` | Las fuentes de este manual |
