#!/usr/bin/env python3
"""Writes the test vectors for the engine's cubic checker (next/tests/cubic_tests.cpp).

    python3 to_vectors.py cubic.txt > cubic_vectors.txt

From the PARI file: every field with its form, the factorization of |D|, the PID generators, the
units and the rows, with the labels degree.py computes; the non-PIDs. Then, by enumeration as in
forms.py, reduced forms with |D| <= 2209 that have a rational root (not fields) and reduced
irreducible forms that are not maximal (not the full ring of integers). Plain text, one record per
line, integers in decimal:

    field a b c d D | fac p e | gen p c0 c1 c2 | unit c0 c1 c2 | row q k | prime c0 c1 c2 e l0 l1 l2 | end
    nopid a b c d D | fac p e | end
    reducible a b c d D
    nonmaximal a b c d D | fac p e | end
"""
import sys
from degree import norm, label, factor, maximal, ram_index
import forms

# The engine compares with pi^2 enclosed in [LOW, HIGH] / 10^30, so the vectors use the exact bound
# too (degree.py uses 333/106 < pi, a slightly larger bound).
S = 10**30
LOW, HIGH = 9869604401089358618834490999876, 9869604401089358618834490999877


def below(D, x):  # is M_K < x ?
    if D > 0:
        return 4 * D < 81 * x * x
    lhs = 64 * abs(D) * S
    if lhs < 81 * LOW * x * x:
        return True
    assert lhs > 81 * HIGH * x * x
    return False


def facs(D):
    return sorted(factor(D).items())


def load(fn):
    for l in open(fn):
        l = l.replace('~', '')
        w = l.split()
        if w[0] == 'NOPID':
            yield 'nopid', (tuple(map(int, w[1].split(','))), int(w[2]))
            continue
        if w[0] != 'FIELD':
            continue
        head, gens, rows, units, gal = l.split(' ; ')
        h = head.split(' ', 5)
        yield h[1], (int(h[2]), int(h[3]), int(h[4]), eval(h[5]), eval(gens), eval(rows), eval(units))


# ---- fields given by PARI's basis (realcubic.txt): change to the basis of their reduced form
from fractions import Fraction
from itertools import product as iproduct


def solve(B, x):  # coordinates of x on the basis B (rows), B unimodular
    n = len(B)
    M = [[Fraction(B[j][i]) for j in range(n)] + [Fraction(x[i])] for i in range(n)]
    for c in range(n):
        k = next(r for r in range(c, n) if M[r][c] != 0)
        M[c], M[k] = M[k], M[c]
        M[c] = [v / M[c][c] for v in M[c]]
        for r in range(n):
            if r != c and M[r][c] != 0:
                M[r] = [a - M[r][c] * b for a, b in zip(M[r], M[c])]
    out = [M[i][n] for i in range(n)]
    assert all(v.denominator == 1 for v in out)
    return [int(v) for v in out]


def table_on(T, B):  # the multiplication table on the basis B (rows, in T's coordinates)
    from degree import mul
    return [[solve(B, mul(T, B[i], B[j])) for j in range(3)] for i in range(3)]


def form_of(T, B):
    """Normalize B so that w t is an integer, then read the form off the table; returns (form, B)."""
    S = table_on(T, B)
    p1, p2 = S[1][2][1], S[1][2][2]
    B = [B[0], [x - p2 * y for x, y in zip(B[1], B[0])], [x - p1 * y for x, y in zip(B[2], B[0])]]
    S = table_on(T, B)
    assert S[1][2][1] == S[1][2][2] == 0
    a, b, d, c = -S[1][1][2], S[1][1][1], S[2][2][1], -S[2][2][2]
    return (a, b, c, d), B, S


def ops(B):
    w, t = B[1], B[2]
    neg = lambda v: [-x for x in v]
    add = lambda u, v: [x + y for x, y in zip(u, v)]
    sub = lambda u, v: [x - y for x, y in zip(u, v)]
    return [[B[0], add(w, t), t], [B[0], sub(w, t), t], [B[0], w, add(t, w)], [B[0], w, sub(t, w)],
            [B[0], t, w], [B[0], neg(w), t], [B[0], w, neg(t)]]


def hessian(f):
    a, b, c, d = f
    return b * b - 3 * a * c, b * c - 9 * a * d, c * c - 3 * b * d


def to_reduced(T):
    """A basis of O on which the table is forms.table of a reduced form."""
    B = [[1, 0, 0], [0, 1, 0], [0, 0, 1]]
    f, B, S = form_of(T, B)
    size = lambda f: (lambda P, Q, R: (P + R, abs(Q), P))(*hessian(f))
    for _ in range(10000):  # descend on the Hessian's size
        best = None
        for C in ops(B):
            g, C2, S2 = form_of(T, C)
            if best is None or size(g) < size(best[0]):
                best = (g, C2, S2)
        if size(best[0]) >= size(f):
            break
        f, B, S = best
    # The last steps: a reduced form near this one (signs and ties).
    seen = [(f, B, S)]
    frontier = [(f, B, S)]
    for _ in range(4):
        nxt = []
        for g, C, S2 in frontier:
            for C3 in ops(C):
                h, C4, S4 = form_of(T, C3)
                nxt.append((h, C4, S4))
        frontier = nxt
        seen += nxt
    cands = [(g, C, S2) for g, C, S2 in seen if forms.reduced(*g)]
    assert cands, 'no reduced form found'
    assert len({g for g, _, _ in cands}) == 1, 'two reduced forms'
    g, C, S2 = cands[0]
    assert forms.table(*g) == S2
    return g, C


def convert(T, gens, rows, units):
    f, B = to_reduced(T)
    tr = lambda x: solve(B, x)
    gens = [(p, [tr(g) for g in gs]) for p, gs in gens]
    rows = [(q, [(tr(g), e) for g, e in gs]) for q, gs in rows]
    units = [tr(u) for u in units]
    return f, forms.table(*f), gens, rows, units


def main(*fns):
    out = []
    dropped = 0
    for tag, x in (r for fn in fns for r in load(fn)):
        if tag == 'nopid':
            f, D = x
            assert forms.disc(*f) == D
            out.append('nopid %d %d %d %d %d' % (f + (D,)))
            out += ['fac %d %d' % pe for pe in facs(D)] + ['end']
            continue
        n, r2, D, T, gens, rows, units = x
        if tag.count(',') == 3:
            f = tuple(map(int, tag.split(',')))
        else:  # a field given by PARI's basis: change to its reduced form's basis
            f, T, gens, rows, units = convert(T, gens, rows, units)
            print('converted %s D = %d to the form %s' % (tag, D, f), file=sys.stderr)
        assert forms.reduced(*f) and forms.disc(*f) == D and forms.table(*f) == T
        out.append('field %d %d %d %d %d' % (f + (D,)))
        out += ['fac %d %d' % pe for pe in facs(D)]
        for p, gs in gens:
            for g in gs:
                if below(D, abs(norm(T, g))):
                    dropped += 1  # needed only under degree.py's larger bound
                    continue
                out.append('gen %d %d %d %d' % ((p,) + tuple(g)))
        out += ['unit %d %d %d' % tuple(u) for u in units]
        for q, gs in rows:
            out.append('row %d %d' % (q, len(gs)))
            for g, e in gs:
                l = label(T, g, q)
                assert ram_index(T, g, q) == e
                out.append('prime %d %d %d %d %d %d %d' % (tuple(g) + (e,) + tuple(l)))
        out.append('end')
    # Negative cases by enumeration (forms.py's ranges).
    X = 2209
    red = nonmax = 0
    for a in range(1, 7):
        for b in range(0, 18):
            for c in range(-60, 61):
                for d in range(-80, 81):
                    D = forms.disc(a, b, c, d)
                    if D == 0 or abs(D) > X or not forms.reduced(a, b, c, d):
                        continue
                    if forms.rational_root(a, b, c, d):
                        out.append('reducible %d %d %d %d %d' % (a, b, c, d, D))
                        red += 1
                    elif not maximal(forms.table(a, b, c, d), D):
                        out.append('nonmaximal %d %d %d %d %d' % (a, b, c, d, D))
                        out += ['fac %d %d' % pe for pe in facs(D)] + ['end']
                        nonmax += 1
    print('\n'.join(out))
    print('vectors: %d generators dropped (bound), %d reducible, %d non-maximal' % (dropped, red, nonmax), file=sys.stderr)


if __name__ == '__main__':
    main(*sys.argv[1:])
