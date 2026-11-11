
<div align="center">

![WIP](https://img.shields.io/badge/work%20in%20progress-yellow?style=for-the-badge)
![System & Kernel](https://img.shields.io/badge/System-brown?style=for-the-badge)
![Unix Shell](https://img.shields.io/badge/Unix-Shell-blue?style=for-the-badge)
![POSIX Compliance](https://img.shields.io/badge/Compliance-POSIX-green?style=for-the-badge)
![C Language](https://img.shields.io/badge/Language-C-red?style=for-the-badge)

*Una implementación desde cero de un shell interactivo compatible con POSIX*

</div>

<div align="center">
  <img src="/images/W_42sh.jpg">
</div>

# 42sh

[README in English](README.md)

### <span style="color:yellow;">**🚨 ESTE README ES UN TEMPLATE Y NO REFLEJA EL ESTADO ACTUAL DEL PROYECTO 🚨**</span>

`42sh` es una implementación personalizada de un shell Unix compatible con POSIX.

Diseñado como un proyecto educativo, este shell proporciona una interfaz potente para la ejecución de comandos, scripting y manipulación de procesos, con soporte para edición de línea de comandos en modo `readline` y `vi`.

Además, se han implementado características avanzadas como globbing, redirecciones, job control y ejecución de scripts.

## ✨ Características

- `Readline personalizado`: Creado desde cero con historial, búsqueda, autocompletado y edición en tiempo real.
- `Modos de edición`: Soporte para los modos **emacs** y **vi**, permitiendo navegación y edición eficiente.
- `Globbing`: Soporte para una gran variedad de patrones.
- `Redirecciones`: Manejo de entrada y salida con redirecciones todas los tipos de redirecciones.
- `Pipes`: Soporte para encadenamiento de comandos mediante tuberías.
- `Builtins`: Gran cantidad de builtins esenciales para la funcionalidad del shell.
- `Scripting`: Soporte completo para ejecución de scripts.
- `Señales`: Manejo adecuado de todas las señales.
- `Variables`: Soporte para variables de shell y de entorno.

## Builtins

42sh incluye los siguientes builtins:

### Alias
- `alias` - Define alias para comandos.
- `unalias` - Elimina alias definidos.

### Variables de entorno
- `declare` - Declara variables y atributos.
- `export` - Define variables de entorno.
- `readonly` - Marca variables como de solo lectura.
- `set` - Muestra o define opciones del shell.
- `shopt` - Configura opciones del shell.
- `unset` - Elimina variables de entorno.

### Sistema de archivos
- `cd` - Cambia el directorio actual.
- `hash` - Mantiene un caché de comandos.
- `pwd` - Muestra el directorio de trabajo actual.

### Historial
- `fc` - Edita y ejecuta comandos previos.
- `history` - Muestra el historial de comandos.

### Gestión de trabajos
- `bg` - Reanuda un trabajo en segundo plano.
- `fg` - Trae un trabajo al primer plano.
- `jobs` - Lista los trabajos en ejecución.
- `kill` - Envía señales a procesos.
- `wait` - Espera la finalización de un proceso.

### Expresiones matemáticas
- `let` - Evalúa expresiones aritméticas.

### Scripting
- `.` - Ejecuta un script en el contexto actual.
- `eval` - Evalúa y ejecuta una cadena de comandos.
- `exec` - Reemplaza el shell actual con un comando.
- `source` - Ejecuta un script en el contexto actual.
- `test` - Evalúa expresiones condicionales.

### Shell
- `banner` - Muestra el banner de 42sh.
- `builtin` - Muestra información sobre comandos internos.
- `command` - Ejecuta un comando sin aplicar alias o funciones.
- `echo` - Imprime texto en la salida estándar.
- `enable` - Activa o desactiva builtins.
- `exit` - Cierra la sesión del shell.
- `help` - Muestra ayuda sobre 42sh.
- `type` - Indica cómo se interpretará un comando.

## Globbing

El shell tiene su propio motor de patrones, compatible con bash 5.2, que usan la expansión de rutas, `case`, `${x#p}`, `${x/p/r}` y compañía, `HISTIGNORE` y el autocompletado:

- `*` - Coincide con cualquier número de caracteres en un solo nivel de directorio.
- `?` - Coincide con un solo carácter (también multibyte).
- `[abc]`, `[a-z]`, `[!abc]` y `[^abc]` - Conjuntos, rangos y su negación, con clases como `[[:alpha:]]`.
- `?(...)`, `*(...)`, `+(...)`, `@(...)` y `!(...)` - Patrones extendidos con `shopt -s extglob`.
- `**` - Con `shopt -s globstar`, cualquier número de subdirectorios; `**/` solo los directorios.
- Opciones `dotglob`, `nullglob`, `failglob`, `nocaseglob`, `nocasematch`, `globskipdots` y `globasciiranges`, y la variable `GLOBIGNORE`.
- Tab sobre una palabra con comodines la sustituye por la única ruta que coincide, o lista las rutas con el segundo Tab.

## Redirecciones y Pipes

Se soportan las siguientes redirecciones:

- `>`   - Redirige la salida estándar a un archivo (sobrescribe).
- `>>`  - Redirige la salida estándar a un archivo (añade al final).
- `<`   - Toma la entrada de un archivo.
- `<<`  - Permite la redirección de entrada con un _heredoc_.
- `<<<` - Redirige una cadena como entrada.
- `>&`  - Duplica descriptores de archivo de salida.
- `<&`  - Duplica descriptores de archivo de entrada.
- `|`   - Conecta la salida de un comando con la entrada de otro.
- `|&`  - Conecta tanto la salida estándar como la de error con la entrada de otro comando.

## Scripting

42sh permite la ejecución de scripts con estructuras de control y operadores lógicos. Ejemplo de script:

```sh
#!/usr/bin/env 42sh

echo "Hola, bienvenido a 42sh"

if [ -f "archivo.txt" ]; then
    echo "El archivo existe"
else
    echo "El archivo no existe"
fi

for i in {1..5}; do
    echo "Iteración $i"
done
```

## 🔧 Instalación

Para compilar el shell:

```sh
make
```

Para ejecutar:

```sh
./42sh
```

Para ejecutar un script:

```sh
./42sh script.sh
```

---

## 📄 Licencia

Este proyecto está licenciado bajo la WTFPL – [Do What the Fuck You Want to Public License](http://www.wtfpl.net/about/).

---

<div align="center">

**📟 Desarrollado como parte del curriculum de 42 School 📟**

*"It's not magic... just pipes and processes"*

</div>

<div align="center">
  <img src="/images/42sh_program.jpg">
</div>
