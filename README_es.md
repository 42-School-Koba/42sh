
<div align="center">

![System & Kernel](https://img.shields.io/badge/System-brown?style=for-the-badge)
![Unix Shell](https://img.shields.io/badge/Unix-Shell-blue?style=for-the-badge)
![bash 5.2](https://img.shields.io/badge/Compatible-bash%205.2-green?style=for-the-badge)
![C Language](https://img.shields.io/badge/Language-C-red?style=for-the-badge)

*Una shell para Unix escrita en C desde cero, compatible con bash 5.2*

</div>

<div align="center">
  <img src="/images/42sh.jpg">
</div>

# 42sh

[README in English](README.md)

`42sh` es una shell para Unix escrita en C desde cero, sin readline, termcap ni ninguna otra biblioteca. Su referencia de comportamiento es bash 5.2: lo que funciona en bash funciona igual en 42sh, con la misma sintaxis, la misma salida, los mismos códigos de salida y los mismos mensajes de error. Donde bash se cae, pierde datos o muestra basura, 42sh lo hace mejor, y cada una de esas diferencias está documentada.

Es el proyecto 42sh de la escuela 42 (enunciado 5.0), llevado mucho más allá del enunciado: cubre el lenguaje de bash casi entero.

📖 **El manual completo es [`docs/42sh.pdf`](docs/42sh.pdf)**: cómo usarlo, el lenguaje, la referencia de cada builtin, opción y variable, cómo está hecho y cómo se prueba.

## ✨ Qué tiene

- **Un editor de línea propio**: modos emacs y vi, líneas de varias filas, caracteres anchos y emojis, deshacer, anillo de cortes, portapapeles del sistema (OSC 52), pegado entre corchetes y repintado al cambiar el tamaño.
- **Historial** compartido entre sesiones sin perder órdenes, búsqueda con `Ctrl+R` y la expansión con `!` completa de readline (palabras, modificadores, `^viejo^nuevo`).
- **Autocompletado según el contexto** de órdenes, ficheros, variables, usuarios y máquinas, y el autocompletado programable de bash (`complete`, `compgen`, `compopt`).
- **El lenguaje de bash**: comillas, todas las redirecciones (también `/dev/tcp`), pipelines, todas las expansiones, arrays indexados y asociativos, `[[ ]]` con expresiones regulares, extglob y globstar, funciones, `case`, `select`, `coproc`, trampas y aritmética.
- **Control de trabajos** completo: `Ctrl+Z`, `fg`, `bg`, `jobs`, `wait`, `disown` y los avisos de bash.
- **63 builtins** con las opciones de bash, las 30 opciones de `set -o` y las 57 de `shopt`.
- **Estabilidad**: ninguna entrada lo hace caer, ni siquiera las que tiran a bash, y nunca pierde memoria ni descriptores, tampoco en sus hijos.

## 🔧 Compilar y ejecutar

Solo hacen falta `make` y clang.

```sh
make                # compila ./42sh
./42sh              # modo interactivo
./42sh script.sh    # ejecuta un script
./42sh -c 'echo {1..3} $((6 * 7))'
```

En modo interactivo se lee `~/.42shrc` y el historial se guarda en `~/.42sh_history`.

## 🧪 Pruebas

Más de 1300 casos se ejecutan en 42sh y en bash y se comparan: la salida, los errores y el código de salida. El editor de línea y el control de trabajos se prueban en un terminal emulado, todo pasa también bajo valgrind y AddressSanitizer, y tres fuzzers (libFuzzer y AFL++) buscan entradas que lo hagan caer.

```sh
make test           # parser y shell, comparados con bash
make test_valgrind  # todas las baterías bajo valgrind
make leaks          # 42sh bajo valgrind, para probarlo a mano (argumentos en ARGS="...")
make docs           # el manual, tras ejecutar en 42sh cada uno de sus ejemplos
```

El detalle está en [`tests/README.md`](tests/README.md).

## 📚 Documentación

| Fichero | Qué es |
| --- | --- |
| [`docs/42sh.pdf`](docs/42sh.pdf) | El manual (también como web local con `make docs`) |
| [`docs/Mejoras.md`](docs/Mejoras.md) | Lo que 42sh hace distinto de bash a propósito, y por qué |
| [`docs/42sh 5.0.pdf`](docs/42sh%205.0.pdf) | El enunciado |

---

## 📄 Licencia

Este proyecto tiene la licencia WTFPL – [Do What the Fuck You Want to Public License](http://www.wtfpl.net/about/).

---

<div align="center">

**📟 Desarrollado como parte del plan de estudios de la escuela 42 📟**

*"No es magia... solo pipes y procesos"*

</div>

<div align="center">
  <img src="/images/42sh_program.jpg">
</div>
