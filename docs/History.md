# Historial de 42sh

## Estructura del Historial

El historial de 42sh se compone de:

`Lista en memoria`: Incluye comandos cargados desde el archivo y comandos ejecutados en la sesión.  
`Archivo de historial`: Almacena comandos de forma persistente entre sesiones. Por defecto `~/.42sh_history`.

Cada comando se almacena con:

- `Line`: Comando almacenado
- `Timestamp`: Fecha y hora en que se almacenó el comando
- `Length`: Longitud del comando almacenado

## Fichero

Cada entrada es `marca\x1Flongitud\x1Forden\n`: la marca de tiempo en segundos y la longitud en bytes de la orden, que puede tener saltos de línea. También se lee el formato de bash (`#marca` antes de la orden y una orden por línea); una entrada sin marca toma la de la anterior.

Varias sesiones pueden compartir el fichero:

- Se escribe bajo `flock` y se reemplaza de forma atómica: un temporal en el mismo directorio que se renombra encima, con los permisos del original. Si `HISTFILE` es un enlace, se escribe en su destino. Lo que no es un fichero normal (`/dev/null`) se escribe tal cual.
- Al salir y con `history -a` se mezcla lo nuevo de la sesión con lo que el fichero tenga, ordenado por marca de tiempo, y se recorta a `HISTFILESIZE` por lo más antiguo. Con `erasedups` se quitan los duplicados de todas las sesiones.
- `history -n` trae las entradas que el fichero no tenía la última vez que esta sesión lo leyó o escribió.
- `history -w` y la salida tras `history -c` o `history -d` sin `histappend` dejan el fichero como la lista en memoria, como bash.

## Variables

Las de bash, con sus valores por defecto. Solo existen en modo interactivo, salvo `HISTCMD`, y se leen después del fichero de inicio (`~/.42shrc`), así que se pueden cambiar ahí.

```bash
HISTFILE=~/.my_custom_history      # Ruta al archivo de historial. Por defecto: `~/.42sh_history`. Sin ella no se guarda
HISTSIZE=500                       # Número máximo de comandos en memoria. Sin ella, sin límite
HISTFILESIZE=500                   # Número máximo de líneas del archivo. Sin ella, sin límite
HISTCONTROL=ignoreboth:erasedups   # Controla como se guardan los comandos en el historial. Por defecto, sin definir
HISTIGNORE="ls:cd:pwd:exit:clear"  # Patrón de comandos a ignorar (separados por `:`)
HISTTIMEFORMAT="%F %T "            # Formato de timestamp para cada comando (YYYY-MM-DD HH:MM:SS)
$HISTCMD                           # El número de la orden en curso en el historial (0 sin historial)
```

- El prompt puedes usar `\!` y `\#` (`PS1='\!\#'`) que es número de comando y número de evento.

### Opciones para `HISTCONTROL`

- `ignorespace`: Ignora comandos que empiezan con espacio
- `ignoredups`: Ignora comandos duplicados consecutivos
- `ignoreboth`: Combina ambos
- `erasedups`: Elimina duplicados en todo el historial

### Notas sobre `HISTIGNORE`

- Los patrones se separan por el caracter `:`
- Se permiten `wildcards` para los comandos
- Se cuenta desde el principio del comando
- El caracter `&` tiene la misma funcionalidad que `ignoredups`
- Los espacios son literales
- Se determina si se añade antes del lexer y despues de la expasión de historial

### Formatos disponibles para `HISTTIMEFORMAT`

| Código | Significado                          | Ejemplo                |
|--------|--------------------------------------|------------------------|
| %Y     | Año con siglo                        | 2025                   |
| %y     | Año sin siglo                        | 25                     |
| %m     | Mes (01–12)                          | 12                     |
| %d     | Día del mes (01–31)                  | 31                     |
| %e     | Día del mes (1–31, espacio)          |  9                     |
| %H     | Hora 24h (00–23)                     | 18                     |
| %I     | Hora 12h (01–12)                     | 06                     |
| %M     | Minutos (00–59)                      | 42                     |
| %S     | Segundos (00–60)                     | 07                     |
| %p     | AM / PM                              | PM                     |
| %R     | Hora 24h HH:MM                       | 18:42                  |
| %T     | Hora 24h HH:MM:SS                    | 18:42:07               |
| %F     | Fecha ISO (YYYY-MM-DD)               | 2025-12-31             |
| %D     | Fecha MM/DD/YY                       | 12/31/25               |
| %c     | Fecha y hora locale                  | Wed Dec 31 18:42:07    |
| %x     | Fecha locale                         | 31/12/25               |
| %X     | Hora locale                          | 18:42:07               |
| %a     | Día abreviado                        | Wed                    |
| %A     | Día completo                         | Wednesday              |
| %b     | Mes abreviado                        | Dec                    |
| %B     | Mes completo                         | December               |
| %j     | Día del año (001–366)                | 365                    |
| %U     | Semana del año (domingo primero)     | 52                     |
| %W     | Semana del año (lunes primero)       | 52                     |
| %Z     | Zona horaria                         | CET                    |
| %%     | Literal '%'                          | %                      |
|

## Navegación del Historial

- `↑` / `Ctrl+P`: Comando anterior
- `↓` / `Ctrl+N`: Comando siguiente
- `Ctrl+R`: Búsqueda incremental hacia atrás
- `Ctrl+S`: Búsqueda incremental hacia adelante
- `k`: Comando anterior (modo vi)
- `j`: Comando siguiente (modo vi)

## Búsqueda interactiva (Ctrl+R)

1. Presiona `Ctrl+R`
2. Escribe texto de búsqueda
3. `Ctrl+R` nuevamente para el siguiente resultado
4. `Enter` para ejecutar
5. `Ctrl+G` o `Esc` para cancelar
6. `→` o `Ctrl+E` para editar sin ejecutar

## Expansión del Historial

La expansión del historial permite referenciar comandos previos usando `!`.

| Sintaxis            | Descripción                                      | Ejemplo        |
|---------------------|--------------------------------------------------|----------------|
| `!!`                | Último comando                                   | `sudo !!`      |
| `!n`                | Comando número n                                 | `!532`         |
| `!-n`               | n comandos atrás                                 | `!-3`          |
| `!string`           | Comando más reciente que empieza con "string"    | `!vim`         |
| `!?string`          | Comando más reciente que contiene "string"       | `!?config`     |
| `!?string?`         | Comando más reciente que contiene "string"       | `!?config?`    |

Como en bash (`pre_process_line`), la expansión se hace línea a línea, cuando el lexer llega a cada una, y no sobre todo lo que devuelve el editor. En un pegado de varias líneas, `!!` de la tercera es la orden de la segunda, que ya se ha ejecutado. El editor solo lee: `src/terminal/input.c` trocea lo leído y expande cada línea antes de darla al lexer.

- Una línea con un evento que no existe se descarta entera, también dentro de un compuesto o de unas comillas, y el pegado sigue con la siguiente.
- Una línea que empieza dentro de comillas simples abiertas en otra anterior no se expande hasta cerrarlas. El lexer guarda las comillas abiertas en `quote` cuando pide la línea siguiente. Los cuerpos de los heredocs no se expanden.
- Con `histverify`, la línea expandida no se ejecuta: se deja en el siguiente prompt para editarla, y el resto del pegado se ejecuta antes. Con `histreedit`, lo mismo con la línea que ha fallado. Sin terminal, como con `42sh -i < fichero`, la línea solo se descarta.
- Un error de sintaxis, o Ctrl+C sobre el trabajo en primer plano, descarta el resto de su línea, y el pegado sigue con la siguiente.

## Opciones del Historial

### `set`

```bash
set -o history           # Habilita el historial (por defecto ON)
set +o history           # Deshabilita el historial
set -o histexpand        # Habilita expansión ! (por defecto ON)
set +o histexpand        # Deshabilita expansión !
set -H                   # Habilita expansión ! (por defecto ON)
set +H                   # Deshabilita expansión !
```

- En modo no interactivo, `history` y `histexpand` está desactivado por defecto.

### `shopt`

```bash
shopt -s histappend      # Al salir, mezcla siempre (sin ella también, salvo tras history -c o -d)
shopt -s histreedit      # Permite re-editar expansiones fallidas
shopt -s histverify      # Muestra expansión ! sin ejecutar (para confirmar)
```

## Builtins

### `history`

Permite administrar el historial de 42sh.

El argumento `offset` define una posición o rango:
- **Número**: Posición absoluta (no siempre coincide con la posición desde el inicio)
- **Número con signo +**: Posición desde el inicio
- **Número con signo -**: Posición desde el final
- **Rango**: Dos `offsets` separados por `-` (`offset`-`offset`)

```bash
history [n]              # Muestra últimos n comandos
history -c               # Limpia historial en memoria
history -d offset        # Elimina entrada en posición offset
history -a [fichero]     # Mezcla en el archivo los comandos nuevos de la sesión
history -n [fichero]     # Añade las entradas que otras sesiones han guardado desde la última lectura
history -r [fichero]     # Lee el archivo y añade sus entradas al final de la lista
history -w [fichero]     # Escribe la lista en el archivo
history -p arg [arg...]  # Expansión de historial sin ejecutar
history -s arg [arg...]  # Añade argumentos como nueva entrada
```

### `fc (fix command)`

Es más potente que `history` para edición y re-ejecución.

Los argumentos `first` y `last` definen el rango:
- **Número**: Posición absoluta
- **Negativo**: Offset desde el final
- **String**: Último comando que empieza con ese string

```bash
fc [-e ename] [-lnr] [first] [last]
fc -s [pat=rep] [command]

fc -l                    # Lista comandos en lugar de editarlos
fc -n                    # Suprime números de línea al listar
fc -r                    # Invierte el orden al listar
fc -e editor             # Especifica el editor a usar (por defecto `$FCEDIT` o `$EDITOR`)
fc -s                    # Re-ejecuta el comando con sustitución
```
