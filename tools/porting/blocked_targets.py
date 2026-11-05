#!/usr/bin/env python3
"""Fase 0 del porting: per ogni artefatto (eseguibile/libreria) non prodotto da
`ninja -k 0`, risale il grafo di build.ninja fino ai comandi FAILED che lo bloccano.
Uso: blocked_targets.py <build-dir>"""
import os, re, sys
from collections import defaultdict
build = sys.argv[1]
text = open(os.path.join(build, 'build.ninja')).read().replace('$\n', ' ')
log = open(os.path.join(build, 'porting-logs', 'build.log')).read()
failed = set(re.findall(r'^FAILED: (?:\[code=\d+\] )?(\S+)', log, re.M))
deps, linked = {}, set()
for m in re.finditer(r'^build ([^:]+?):\s*(\S+)(.*)$', text, re.M):
    outs = [o for o in m.group(1).split() if o != '|']
    ins = m.group(3).replace('|', ' ').split()  # incluse le order-only (||)
    for o in outs:
        deps[o] = ins
        if re.match(r'CXX_(EXECUTABLE|STATIC_LIBRARY)_LINKER', m.group(2)):
            linked.add(o)
memo = {}
def roots(t, seen=()):
    if t in failed:
        return {t}
    if t in memo:
        return memo[t]
    r = set()
    for d in deps.get(t, []):
        if d in seen: continue
        if d in deps and not os.path.exists(os.path.join(build, d)):
            r |= roots(d, seen + (t,))
    memo[t] = r
    return r
artefacts = sorted(linked)
blocked = defaultdict(list)
for t in sorted(artefacts):
    if os.path.exists(os.path.join(build, t)):
        continue
    for r in roots(t) or {'(sconosciuto)'}:
        blocked[r].append(t)
print(f'artefatti totali: {len(artefacts)}, prodotti: {sum(os.path.exists(os.path.join(build, t)) for t in artefacts)}')
for r, ts in sorted(blocked.items(), key=lambda kv: -len(kv[1])):
    print(f'{len(ts):4d}  {r}')
    print('      ' + ' '.join(ts))
