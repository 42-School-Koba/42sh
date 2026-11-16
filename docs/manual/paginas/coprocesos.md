# Coprocesos

Un coproceso es una orden en segundo plano conectada al shell por dos tuberías: el shell le escribe por una y lee lo que contesta por la otra. Sirve para conversar con un programa que sigue vivo entre pregunta y pregunta, como `bc`.

```consola-aprox
$ coproc CALC { bc -l; }
[1] 4242
$ echo '2^10' >&"${CALC[1]}"; read -u "${CALC[0]}" r; echo "2^10 = $r"
2^10 = 1024
$ echo 'scale=3; 1/3' >&"${CALC[1]}"; read -u "${CALC[0]}" r; echo "1/3 = $r"
1/3 = .333
$ exec {CALC[1]}>&-; wait $CALC_PID; echo "terminó con $?"
terminó con 0
```

`coproc NOMBRE orden` crea el array `NOMBRE`: `${NOMBRE[0]}` es el descriptor del que se lee lo que la orden escribe y `${NOMBRE[1]}` aquel en el que se escribe lo que la orden lee. `NOMBRE_PID` es su PID. Sin nombre, se llama `COPROC`.

Cerrar el descriptor de escritura es como mandarle el fin de la entrada: la orden termina y `wait` recoge su código. Como en bash, solo puede haber un coproceso vivo a la vez; uno nuevo avisa (`warning: execute_coproc: coproc [PID:COPROC] still exists`) y sustituye al anterior.

Lo mismo se puede hacer a mano con una sustitución de procesos y `exec`, pero el coproceso se encarga de crear las tuberías y de cerrarlas en las órdenes que no las necesitan.
