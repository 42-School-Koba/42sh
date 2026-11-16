# Documentación

| Fichero | Qué es |
| --- | --- |
| [`42sh 5.0.pdf`](42sh%205.0.pdf) | El enunciado, versión 5.0 |
| [`Mejoras.md`](Mejoras.md) | Lo que 42sh hace distinto de bash a propósito, porque bash se cae, pierde datos o muestra basura. Cada apartado tiene sus casos en `tests/shell/casos/mejoras.txt` |
| [`History.md`](History.md) | El historial: el formato del fichero, cómo lo comparten varias sesiones y la expansión con `!` |
| [`Jobs.md`](Jobs.md) | El control de trabajos: grupos de procesos, el terminal, pipelines y subshells |
| [`evaluacion/`](evaluacion/) | La hoja de evaluación supuesta (`hoja.md`, con las pruebas para copiar y pegar), hecha con las dos hojas antiguas de la intra (en PDF) y el enunciado, porque la real no se ve hasta entregar; y el ensayo de la defensa, con sus scripts |

Las pruebas automáticas se explican en [`tests/README.md`](../tests/README.md).

## Referencias

- [Bash Reference Manual](https://www.gnu.org/software/bash/manual/bash.html)
- [Código de bash](https://github.com/tianon/mirror-bash/tree/master) (espejo en GitHub)
- [GNU Readline](https://tiswww.case.edu/php/chet/readline/readline.html) y [GNU History](https://tiswww.case.edu/php/chet/readline/history.html)
- [POSIX: Shell Command Language](https://pubs.opengroup.org/onlinepubs/9799919799/utilities/V3_chap02.html)
- [Bash cheatsheet](https://devhints.io/bash)
- [Redirecciones explicadas](https://catonmat.net/bash-one-liners-explained-part-three)
- [The Termcap Library](https://www.gnu.org/software/termutils/manual/termcap-1.3/html_mono/termcap.html)
