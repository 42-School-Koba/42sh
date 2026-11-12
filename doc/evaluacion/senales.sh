# Señales de los hijos (hoja, "Señales"). Se ejecuta DENTRO de 42sh, en modo interactivo:
#
#	. $EVAL/senales.sh
#
# Cada hijo se mata a sí mismo con una señal. 42sh tiene que escribir el aviso que escribe bash
# ("Segmentation fault (core dumped)", "Killed", "Hangup"...), seguir vivo y devolver el
# prompt. Las que por defecto se ignoran (CHLD, CONT, URG, WINCH) no escriben nada.
# STOP, TSTP, TTIN y TTOU detienen al hijo en vez de matarlo: van aparte, en la guía.
#
# INT va la última: como en bash, un hijo que muere por SIGINT cuenta como un Ctrl+C del
# usuario, y el shell corta lo que estaba ejecutando (el resto de este fichero).

for senal in HUP QUIT ILL TRAP ABRT BUS FPE KILL USR1 SEGV USR2 PIPE ALRM TERM \
		CHLD CONT URG XCPU XFSZ VTALRM PROF WINCH IO PWR SYS RTMIN RTMAX; do
	echo "--- SIG$senal"
	sh -c "kill -s $senal \$\$"
	echo "código: $?"
done

# La forma de la hoja, con python
if command -v python3 > /dev/null; then
	echo "--- SIGSEGV con python"
	python3 -c 'import os, signal; os.kill(os.getpid(), signal.SIGSEGV)'
	echo "código: $?"
fi

echo "--- 42sh sigue vivo"

# La última: corta el fichero aquí, como bash. Después solo sale el prompt
echo "--- SIGINT (corta lo que queda, como un Ctrl+C)"
sh -c 'kill -s INT $$'
echo "esto no debe salir"
