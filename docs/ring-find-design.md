# Ring finder: `wallet ring-find` (design, 2026-12-15)

Status: design, not built. A client change only; no protocol change.

## Why

`wallet ring-open --d D --vectors FILE` opens a ring from a ready-made
certificate. The only certificates today come from
`experiments/extensions/gen_quadratic_vectors_v2.gp`, run by hand for every
field eligible at primes up to PMAX = 50 (about 3,700 lines). An outside user
has no way to pick an unclaimed field and make its certificate. The finder
closes that gap.

## What it does

```
wallet ring-find --network ID --connect HOST:PORT --query PATH
                 [--d D | --from D] [--count N] [--gp PATH] [--out FILE] [--open --key FILE ...]
```

1. **Ask the follower** (rings query, type 67, plus status) for the open
   rings, the frontier F, gate 1, and open rings against the limit
   (parameter 66). If gate 1 is closed or the limit is reached, say so and
   stop: a commit would be refused anyway.
2. **Pick D.** With `--d D`, that field. Otherwise the smallest fundamental
   D ≥ `--from` (default 5) with |D| ≤ F² that is not an open ring. Only real
   fields remain in practice: the nine imaginary PIDs (Heegner–Stark) are
   tiny and opened early.
3. **Make the certificate** by running `gp` as a separate process on that one
   D (the v2 script turned into a per-field function): class number, the
   generators of the non-inert primes up to the Minkowski bound, reduced by
   the unit (R10), and the unit. Output is one `FIELD` line in the existing
   vectors format, so `ring-open` reads it unchanged. If the class number is
   above 1 (`NOCERT`), move to the next D, up to `--count` tries.
4. **Check before paying.** Run the chain's own C++ verifier on the line
   (fundamental D, every non-inert prime up to M_K, norms, unit, size
   limits). A certificate the validators would refuse never costs the
   deposit and fee.
5. **Write or open.** Write the line to `--out`, or with `--open` hand it
   straight to the `ring-open` path (commit, wait, reveal, resume file).

## Decisions in the design

- **PARI only finds; the chain checks.** As now: PARI's class group may use
  GRH, but the certificate is checked unconditionally by Minkowski's bound.
- **gp as a separate program, not a linked library.** PARI is GPL; the
  wallet is MIT. Calling `gp` keeps them apart, and the user installs PARI
  themselves (`--gp PATH`, default `gp` on the PATH). Without gp, `ring-find`
  says so and `ring-open --vectors` still works.
- **No knowledge of sealed commits.** Commits are hashes, so the finder
  cannot see that someone else committed to the same D. The earliest commit
  wins (R5); the loser's deposit comes back with its valid reveal, and the
  fee is the cost of the race. Choosing `--from` away from the smallest D lowers the chance.
- **One field at a time.** No tables; nothing is computed for fields nobody
  opens.

## Measured (PARI 2.15.4, val1, 2026-12-15)

Real fundamental D in [B, B + 400]:

| B | fields | PIDs | largest unit (digits) | PARI time per field |
|---|---|---|---|---|
| 10^4 | 120 | 44 | 80 | 1 ms |
| 10^5 | 123 | 37 | 275 | 2 ms |
| 10^6 | 123 | 35 | 927 | 3 ms |
| 10^7 | 120 | 28 | 2,714 | 5 ms |
| 10^8 | 121 | 20 | 8,886 | 9 ms |
| 10^9 | 119 | 17 | 30,737 | 23 ms |

Finding a certificate is cheap at every size we will see soon.

**Limit found:** certificate integers are capped at 4,096 bytes (about 9,860
digits, `max_certificate_integer_bytes`). The fundamental unit passes that
cap at around D ~ 10^8, so beyond it some real PIDs cannot be certified as
the rules stand. Not urgent (the open-rings limit is 40 to 50 and small D
come first), but before rings reach that size: a larger cap for the unit, or
a compact unit form (a product of small factors), is a decision to take.

## Not in scope

- Higher degrees (cubic, quartic): their own generators later.
- Choosing which ring is worth more: the finder takes the smallest free D.
- Testing: unit tests for the D picker and the gp output parser; one drill
  on testnet 3 opening a fresh ring with `ring-find --open`.
