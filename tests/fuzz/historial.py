#!/usr/bin/env python3
"""Prueba diferencial de la expansión del historial.

Genera líneas al azar con eventos, designadores de palabras, modificadores, comillas
y sustituciones (!!, !$, !:2-, :s/a/b/, ^a^b, !#...), las expande con history -p
en cada shell sobre el mismo historial y compara la salida, los errores y el código.

    tests/fuzz/historial.py [-n casos] [-s semilla] [-H] [-v] shell referencia

Por ejemplo: tests/fuzz/historial.py ./42sh bash. Con -H, antes se hace set -H, que
en bash hace que las comillas simples protejan y que ;&()|<> cierren el texto de
!texto. Sale con 1 si hay alguna diferencia.
"""
import argparse, random, subprocess, sys

ATOMS = ['!', '!!', '!$', '!^', '!*', '!:', '!:1', '!:0-2', '!-2', '!1', '!e', '!?b?', '!?', '!#',
	'^', '^a^b', '^a^b^', ':s/a/b/', ':gs/o/0/', ':&', ':g&', ':h', ':t', ':r', ':e', ':p', ':q',
	':x', ':G', '%', '$', '*', '-', '"', "'", '\\', '$(', ')', '`', '#', ' ', 'a', 'b', 'echo',
	'/x/y.z', '=', '[', ']', '{', '}', '$!', '${!', '!(', ';', '&', '|', '<', '>', '\n', '?', '2', '0']

HISTORY = ['echo a b c', 'ls -l /usr/bin/x.tar.gz > out 2>&1', 'printf "%s" "a b" $(echo x)', 'cd /tmp; vim foo.c']

def quote(text):
	return "'" + text.replace("'", "'\\''") + "'"

def run(shell, prefix, case):
	command = prefix + f"history -p -- {quote(case)}; echo \"rc=$?\"; history -p '!?' '!:%' '!!:&' 2>/dev/null"
	result = subprocess.run([shell, '-c', command], capture_output=True, timeout=10)
	errors = result.stderr.decode('latin1')
	for name in ('bash:', '42sh:'):
		errors = errors.replace(name, 'SH:')
	return result.stdout, errors

def main():
	parser = argparse.ArgumentParser()
	parser.add_argument('-n', type=int, default=300)
	parser.add_argument('-s', type=int, default=None)
	parser.add_argument('-H', action='store_true')
	parser.add_argument('-v', action='store_true')
	parser.add_argument('shell')
	parser.add_argument('reference')
	args = parser.parse_args()

	seed = args.s if args.s is not None else random.randrange(1 << 30)
	rng = random.Random(seed)
	prefix = ('set -H; ' if args.H else '') + 'set -o history; ' + ''.join(f"history -s {quote(line)}; " for line in HISTORY)
	differences = 0
	for _ in range(args.n):
		case = ''.join(rng.choice(ATOMS) for _ in range(rng.randint(1, 8)))
		got, expected = run(args.shell, prefix, case), run(args.reference, prefix, case)
		if 'Sanitizer' in got[1] or 'runtime error' in got[1] or got != expected:
			differences += 1
			if args.v:
				print(f"{case!r}\n  {args.reference}: {expected}\n  {args.shell}: {got}")
	print(f"semilla {seed}: {differences} diferencias de {args.n}")
	return 1 if differences else 0

if __name__ == '__main__':
	sys.exit(main())
