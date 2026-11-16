
<div align="center">

![System & Kernel](https://img.shields.io/badge/System-brown?style=for-the-badge)
![Unix Shell](https://img.shields.io/badge/Unix-Shell-blue?style=for-the-badge)
![bash 5.2](https://img.shields.io/badge/Compatible-bash%205.2-green?style=for-the-badge)
![C Language](https://img.shields.io/badge/Language-C-red?style=for-the-badge)

*A Unix shell written from scratch in C, compatible with bash 5.2*

</div>

<div align="center">
  <img src="/images/42sh.jpg">
</div>

# 42sh

[README en Español](README_es.md)

`42sh` is a Unix shell written in C from scratch, without readline, termcap or any other library. Its behavioral reference is bash 5.2: whatever works in bash works the same in 42sh, with the same syntax, output, exit codes and error messages. Where bash crashes, loses data or prints garbage, 42sh does better, and every such difference is documented.

It is the 42sh project of the 42 school (subject version 5.0), taken far beyond the subject: it covers almost the whole bash language.

📖 **The full manual (in Spanish) is [`docs/42sh.pdf`](docs/42sh.pdf)**: how to use it, the language, a reference for every builtin, option and variable, how it is built and how it is tested.

## ✨ Features

- **Its own line editor**: emacs and vi modes, multi-line editing, wide characters and emoji, undo, kill ring, system clipboard (OSC 52), bracketed paste and redraw on resize.
- **History** shared between sessions without losing commands, incremental search with `Ctrl+R`, and readline's full `!` expansion (word designators, modifiers, `^old^new`).
- **Context-aware completion** of commands, files, variables, users and hosts, plus bash's programmable completion (`complete`, `compgen`, `compopt`).
- **The bash language**: quoting, every redirection (including `/dev/tcp`), pipelines, all expansions, indexed and associative arrays, `[[ ]]` with regular expressions, extglob and globstar, functions, `case`, `select`, `coproc`, traps and arithmetic.
- **Full job control**: `Ctrl+Z`, `fg`, `bg`, `jobs`, `wait`, `disown` and bash's notifications.
- **63 builtins** with bash's options, the 30 `set -o` options and the 57 `shopt` options.
- **Stability**: no input crashes it, not even those that crash bash, and it never leaks memory or file descriptors, not even in its children.

## 🔧 Build and run

Only `make` and clang are needed.

```sh
make                # builds ./42sh
./42sh              # interactive mode
./42sh script.sh    # runs a script
./42sh -c 'echo {1..3} $((6 * 7))'
```

Interactive sessions read `~/.42shrc` and save their history in `~/.42sh_history`.

## 🧪 Tests

More than 1300 cases are run in both 42sh and bash and compared: output, errors and exit code. The line editor and job control are tested in an emulated terminal, everything also runs under valgrind and AddressSanitizer, and three fuzzers (libFuzzer and AFL++) look for crashes.

```sh
make test           # parser and shell, compared with bash
make test_valgrind  # every suite under valgrind
make leaks          # 42sh under valgrind, to try it by hand (arguments in ARGS="...")
make docs           # the manual, after running each of its examples in 42sh
```

See [`tests/README.md`](tests/README.md) for the details.

## 📚 Documentation

| File | What it is |
| --- | --- |
| [`docs/42sh.pdf`](docs/42sh.pdf) | The manual (also as a local website with `make docs`) |
| [`docs/Mejoras.md`](docs/Mejoras.md) | What 42sh does differently from bash on purpose, and why |
| [`docs/42sh 5.0.pdf`](docs/42sh%205.0.pdf) | The subject |

---

## 📄 License

This project is licensed under the WTFPL – [Do What the Fuck You Want to Public License](http://www.wtfpl.net/about/).

---

<div align="center">

**📟 Developed as part of the 42 School curriculum 📟**

*"It's not magic... just pipes and processes"*

</div>

<div align="center">
  <img src="/images/42sh_program.jpg">
</div>
