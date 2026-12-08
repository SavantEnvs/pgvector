#!/usr/bin/env python3
# Writes the committed seed corpora mayhem/<target>/testsuite/ from upstream test/sql literals.
# Usage: python3 mayhem/harnesses/gen_seeds.py <repo root>
import os, re, struct, sys, glob
root = sys.argv[1]
M = os.path.join(root, 'mayhem')
lits = {'vector': set(), 'halfvec': set(), 'sparsevec': set()}
for f in sorted(glob.glob(os.path.join(root, 'test/sql/*.sql'))):
    for m in re.finditer(r"'([\[{][^']*)'::(vector|halfvec|sparsevec)(\((\d+)\))?", open(f).read()):
        lits[m.group(2)].add((m.group(1), int(m.group(4)) if m.group(4) else -1))
def w(t, i, data):
    d = os.path.join(M, t, 'testsuite'); os.makedirs(d, exist_ok=True)
    open(os.path.join(d, 'seed%02d' % i), 'wb').write(data)
def vrecv(vals): return struct.pack('>hh', len(vals), 0) + b''.join(struct.pack('>f', v) for v in vals)
def hrecv(vals): return struct.pack('>hh', len(vals), 0) + b''.join(struct.pack('>e', v) for v in vals)
def srecv(dim, idx, vals): return struct.pack('>iii', dim, len(idx), 0) + b''.join(struct.pack('>i', i) for i in idx) + b''.join(struct.pack('>f', v) for v in vals)
for t in lits:
    for i, (s, tm) in enumerate(sorted(lits[t])[:30]):
        w('fuzz_%s_in' % t, i, struct.pack('<h', tm) + s.encode())
for i, v in enumerate([[1,2,3], [0], [1.5,-2.25,1e10], [0,0,0,0], [float('inf')], [1]*16]):
    w('fuzz_vector_recv', i, vrecv(v))
    w('fuzz_halfvec_recv', i, hrecv([min(x, 65504) for x in v]))
for i, (d, ix, vs) in enumerate([(5,[0,2],[1.5,2]), (3,[],[]), (10,[0,1,9],[1,-1,3]), (1,[0],[0.5]), (16000,[15999],[1])]):
    w('fuzz_sparsevec_recv', i, srecv(d, ix, vs))
pairs = {0: [('[1,2,3]','[4,5,6]'), ('[0,0]','[3,4]'), ('[1,2]','[1,2,3]')],
         1: [('[1,2,3]','[4,5,6]'), ('[0,0]','[3,4]')],
         2: [('{1:1,3:2}/5','{2:1,3:3}/5'), ('{}/3','{1:1}/3')]}
i = 0
for ty, ps in pairs.items():
    for op in range(16 if ty < 2 else 8):
        a, b = ps[op % len(ps)]
        w('fuzz_vector_ops', i, bytes([ty, op]) + struct.pack('<ii', 2, 3 if op != 13 else 2) + a.encode() + b'\n' + b.encode()); i += 1
for op in range(2):
    w('fuzz_vector_ops', i, bytes([3, op]) + struct.pack('<ii', 3, 0) + b'\xf0\x0f\xaa\n\x0f\xf0\x55'); i += 1
i = 0
for et, fmt in enumerate(['<i', '<f', '<d']):
    for tt in range(3):
        for flags in (1, 1 | 8, 5):
            w('fuzz_array_to_vector', i, bytes([et, tt]) + struct.pack('<h', -1 if flags != 5 else 3) + bytes([flags]) + (b'\x07' if flags & 4 else b'') + b''.join(struct.pack(fmt, x) for x in (1, 0, 3))); i += 1
