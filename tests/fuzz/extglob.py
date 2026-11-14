#!/usr/bin/env python3
"""Prueba diferencial de extglob.

Genera patrones y cadenas al azar y compara lo que da cada shell en [[ ]],
case, ${s#p}, ${s##p}, ${s%p} y ${s%%p} con un comparador de referencia
escrito aquí por fuerza bruta, independiente del de 42sh y del de bash.

    tests/fuzz/extglob.py [-n casos] [-s semilla] [-l longitud] [-v] shell...

Por ejemplo: tests/fuzz/extglob.py ./42sh bash. Sale con 1 si el primer shell
da algún resultado distinto de la referencia.
"""
import argparse, functools, random, subprocess, sys

sys.setrecursionlimit(10000)

# region Generador
def generate(rng, count, length):
	def atom(depth):
		if depth < 3 and rng.random() < 0.3:
			alternatives = [pattern(depth + 1, rng.randint(0, 3)) for _ in range(rng.randint(1, 2))]
			return rng.choice('!@*+?') + '(' + '|'.join(alternatives) + ')'
		return rng.choice(['a', 'b', '.', '*', '?', '[ab]', '[!a]', '\\*', 'x'])
	def pattern(depth, size):
		return ''.join(atom(depth) for _ in range(size))
	for _ in range(count):
		text = ''.join(rng.choice('abx.*') for _ in range(rng.randint(0, length)))
		yield text, pattern(0, rng.randint(1, 4))

def quote(text):
	return "'" + text.replace("'", "'\\''") + "'"

def script(cases):
	lines = []
	for index, (text, pat) in enumerate(cases):
		lines.append(f"s={quote(text)}; [[ $s == {pat} ]]; m=$?; case $s in {pat}) c=0;; *) c=1;; esac; "
			f"printf '%s\\n' {index}:\"$m$c|${{s#{pat}}}|${{s##{pat}}}|${{s%{pat}}}|${{s%%{pat}}}\"")
	return '\n'.join(lines) + '\n'
# endregion

# region Referencia
def parse(pat, i=0, stop=''):
	sequence, alternatives = [], []
	while i < len(pat):
		c = pat[i]
		if c in stop:
			alternatives.append(tuple(sequence))
			sequence = []
			i += 1
			if c == ')': return tuple(alternatives), i
			continue
		if c in '!@*+?' and i + 1 < len(pat) and pat[i + 1] == '(':
			inner, i = parse(pat, i + 2, '|)')
			sequence.append(('ext', c, inner))
		elif c == '*': sequence.append(('star',)); i += 1
		elif c == '?': sequence.append(('any',)); i += 1
		elif c == '\\': sequence.append(('lit', pat[i + 1])); i += 2
		elif c == '[':
			end = pat.index(']', i + 2)
			body = pat[i + 1:end]
			negated = body[0] == '!'
			sequence.append(('class', negated, body[1:] if negated else body))
			i = end + 1
		else: sequence.append(('lit', c)); i += 1
	alternatives.append(tuple(sequence))
	return tuple(alternatives), i

def matcher(pat, text):
	"""Devuelve match(i, j): si el patrón coincide con text[i:j] entero."""
	top, _ = parse(pat)
	@functools.lru_cache(None)
	def sequence(seq, k, i, j):
		if k == len(seq): return i == j
		node = seq[k]
		if node[0] == 'lit': return i < j and text[i] == node[1] and sequence(seq, k + 1, i + 1, j)
		if node[0] == 'any': return i < j and sequence(seq, k + 1, i + 1, j)
		if node[0] == 'class':
			return i < j and (text[i] in node[2]) != node[1] and sequence(seq, k + 1, i + 1, j)
		return any(single(node, i, m) and sequence(seq, k + 1, m, j) for m in range(i, j + 1))
	@functools.lru_cache(None)
	def alternative(alts, i, j):
		return any(sequence(seq, 0, i, j) for seq in alts)
	@functools.lru_cache(None)
	def repeat(alts, i, j):
		if alternative(alts, i, j): return True
		return any(alternative(alts, i, m) and repeat(alts, m, j) for m in range(i + 1, j))
	def single(node, i, m):
		if node[0] == 'star': return True
		op, alts = node[1], node[2]
		if op == '@': return alternative(alts, i, m)
		if op == '?': return i == m or alternative(alts, i, m)
		if op == '*': return i == m or repeat(alts, i, m)
		if op == '+': return repeat(alts, i, m)
		return not alternative(alts, i, m)
	return lambda i, j: alternative(top, i, j)

def expected(text, pat):
	match, size = matcher(pat, text), len(text)
	def first(cuts, test):
		return next((cut for cut in cuts if test(cut)), None)
	def keep(cut, side):
		if cut is None: return text
		return text[cut:] if side == 'tail' else text[:cut]
	status = '0' if match(0, size) else '1'
	shortest_prefix = keep(first(range(size + 1), lambda k: match(0, k)), 'tail')
	longest_prefix = keep(first(range(size, -1, -1), lambda k: match(0, k)), 'tail')
	shortest_suffix = keep(first(range(size, -1, -1), lambda k: match(k, size)), 'head')
	longest_suffix = keep(first(range(size + 1), lambda k: match(k, size)), 'head')
	return f"{status}{status}|{shortest_prefix}|{longest_prefix}|{shortest_suffix}|{longest_suffix}"
# endregion

# region Principal
def main():
	parser = argparse.ArgumentParser()
	parser.add_argument('-n', type=int, default=4000, help='casos')
	parser.add_argument('-s', type=int, default=None, help='semilla')
	parser.add_argument('-l', type=int, default=8, help='longitud máxima de las cadenas')
	parser.add_argument('-v', action='store_true', help='muestra cada diferencia')
	parser.add_argument('shells', nargs='+')
	args = parser.parse_args()
	seed = args.s if args.s is not None else random.randrange(1 << 30)
	cases = list(generate(random.Random(seed), args.n, args.l))
	code = script(cases)
	want = [expected(text, pat) for text, pat in cases]
	print(f"semilla {seed}, {len(cases)} casos")
	status = 0
	for position, shell in enumerate(args.shells):
		run = subprocess.run([shell, '-O', 'extglob'], input=code, capture_output=True, text=True, timeout=600)
		got = {}
		for line in run.stdout.splitlines():
			index, _, value = line.partition(':')
			if index.isdigit(): got[int(index)] = value
		wrong = [i for i in range(len(cases)) if got.get(i) != want[i]]
		print(f"{shell}: {len(wrong)} distintos de la referencia")
		if args.v:
			for i in wrong:
				text, pat = cases[i]
				print(f"  s={quote(text)} p={pat}  referencia {want[i]}  {shell} {got.get(i)}")
		if position == 0 and (wrong or run.returncode > 128): status = 1
	return status

if __name__ == '__main__':
	sys.exit(main())
# endregion
