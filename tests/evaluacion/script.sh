# Bonus "Shell script" de la hoja: un script con while, for, if, case, funciones, recursión,
# expansiones, heredocs, subshells, sustituciones de comandos y trampas. La salida no depende
# de la máquina, así que se compara con bash:
#
#	diff <(bash tests/evaluacion/script.sh) <(./42sh tests/evaluacion/script.sh) && echo IGUAL
#
# Desde 42sh se ejecuta con $EVAL/script.sh. No lleva #! a propósito: así lo lee el shell que
# lo lanza (42sh lo lee él mismo, como bash con un script sin #!). Con "#!/usr/bin/env bash"
# lo ejecutaría bash y no se probaría 42sh.

# Funciones, recursión y return
factorial() {
	if [ "$1" -le 1 ]; then
		echo 1
		return
	fi
	echo $(( $1 * $(factorial $(( $1 - 1 ))) ))
}
echo "5! = $(factorial 5)"

fibonacci() {
	local a=0 b=1 i=0
	while [ $i -lt "$1" ]; do
		printf '%s ' "$a"
		local t=$b
		b=$((a + b))
		a=$t
		i=$((i + 1))
	done
	echo
}
fibonacci 12

# for con lista, con llaves y con (( ))
for fruta in manzana pera "uva blanca"; do
	echo "fruta: $fruta"
done
for n in {1..5}; do printf '%s,' "$n"; done; echo
for (( i = 10; i > 0; i -= 3 )); do printf '%s ' "$i"; done; echo

# case con patrones
clasifica() {
	case "$1" in
		[0-9]*)			echo "$1: número" ;;
		*.c|*.h)		echo "$1: fuente de C" ;;
		[A-Z]*)			echo "$1: mayúscula" ;;
		"")				echo "(vacío)" ;;
		*)				echo "$1: otra cosa" ;;
	esac
}
for palabra in 42 main.c Hola mundo ""; do clasifica "$palabra"; done

# until, break y continue
n=0
until [ $n -ge 10 ]; do
	n=$((n + 1))
	[ $((n % 2)) -eq 0 ] && continue
	[ $n -gt 7 ] && break
	printf 'impar %s\n' "$n"
done

# Expansiones de parámetros
ruta=/usr/local/lib/libft.a
echo "${ruta##*/} ${ruta%/*} ${ruta#/usr} ${#ruta}"
echo "${sin_definir:-por defecto} ${sin_definir-x}${sin_definir:+nunca}"
nombre=mundo
echo "${nombre^} ${nombre^^} ${nombre/u/U} ${nombre:1:3}"

# Arrays
lista=(uno dos "tres cuatro")
echo "${#lista[@]} elementos: ${lista[1]} / ${lista[*]}"
for elemento in "${lista[@]}"; do echo "[$elemento]"; done

# Heredoc, con y sin expansión
cat << FIN
el nombre es $nombre y 2+2=$((2 + 2))
FIN
cat << 'FIN'
sin expandir: $nombre $((2 + 2))
FIN

# Subshell que no cambia el padre, grupo que sí
x=fuera
( x=dentro; echo "subshell: $x" )
echo "después del subshell: $x"
{ x=grupo; echo "grupo: $x"; }
echo "después del grupo: $x"

# Pipes y redirecciones
printf 'c\na\nb\n' | sort | tr '\n' ' '; echo
tmp=$(mktemp)
echo primera > "$tmp"
echo segunda >> "$tmp"
while read -r linea; do echo "leído: $linea"; done < "$tmp"
rm -f "$tmp"

# Códigos de salida y operadores lógicos
false || echo "false || echo"
true && echo "true && echo"
! false && echo "negación"
( exit 3 ); echo "código del subshell: $?"

# test y [[ ]]
[ -d / ] && [ ! -f / ] && echo "/ es un directorio"
[[ abc == a* && 5 -gt 3 ]] && echo "[[ ]] con patrón y números"

# Trampas
trap 'echo "trampa EXIT"' EXIT
echo fin del script
