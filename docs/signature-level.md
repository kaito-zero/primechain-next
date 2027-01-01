# ML-DSA-65 or ML-DSA-87

`next-plan.md` ("Security", item 2) holds the move from ML-DSA-65 to ML-DSA-87 "until the advisory's
details are public". They are now. This note has what was published, what the larger set costs us, and
what a move would touch. It changes no rule.

## What was published

- **NSA, advisory PP-26-4956 (December 2026):** ML-DSA-87 for digital signatures in any use case, at all
  classification levels. It binds US national security systems, not us.
  <https://media.defense.gov/2026/Dec/01/2004039413/-1/-1/0/CSA_Immediate_Actions_Push_Toward_PQC.PDF>
- **CIRG, on the lattice papers of 30 November 2026:** the new attack needs far more computation than the
  best known ones, so nothing is broken; choose the highest security level each application can support,
  prefer hybrids of different foundations, and keep schemes replaceable. <https://cirg.org/statements/1/>

We already have the hybrid and the replaceable scheme. The level is the part left open.

## Time

`primechain-next-signature-bench 2000` on one core of a 2.1 GHz Xeon, 600-byte messages, microseconds of
CPU, median and 90th percentile. Portable C, as in our builds.

| | key, bytes | signature, bytes | make a key | sign | check |
|---|---:|---:|---:|---:|---:|
| ML-DSA-65 | 1,952 | 3,309 | 124 / 136 | 323 / 740 | 113 / 125 |
| ML-DSA-87 | 2,592 | 4,627 | 174 / 188 | 413 / 839 | 181 / 197 |
| Ed448 (kept either way) | 57 | 114 | 167 / 181 | 172 / 186 | 181 / 196 |

A hybrid check is both halves: about 294 us now and 362 us with ML-DSA-87, 23% more.

## Size

| | now | with ML-DSA-87 | |
|---|---:|---:|---:|
| hybrid public key | 2,010 | 2,650 | +640 |
| hybrid signature | 3,424 | 4,742 | +1,318 |
| a block's seal: two certificates of two signatures, and the miner's signed submission with its key | 19,130 | 26,360 | +7,230 |

The seal figures count only keys and signatures. What matters is where the bytes stay:

- **Blocks: nothing.** Signatures are not in blocks, and seals are compacted away after the recent
  heights (`scale-estimates.md`).
- **Accounts: 640 bytes each, for good.** A key is registered once and kept. That is 640 MB more at a
  million accounts, where `memory-audit.md` already has keys at 2.1 GB.
- **The wire: 1,318 bytes for every signed message.**

Both sizes fit the present limits (8,192 for a signature, 4,096 for a bank's service key).

## What a move would touch

- A new key tag and address prefix, and a new derivation label, in `keys.hpp` and `keys.cpp`. The 24 words
  and the key file stay: both hold only the seed.
- Every address changes, because an address is the hash of the key. On a running chain each holder signs
  one migration. At a testnet reset there is nothing to migrate.
- Genesis validator keys, and the pinned addresses in `next_keys` and `mobile_core`.
- Plain ML-DSA-65 keys (bank service keys, addresses from v1) are a separate choice.

## Suggestion

Move at the next testnet reset, before there are balances to migrate. The cost is a quarter more time per
check and 640 bytes per account; the same move after launch costs every holder a transaction.

## Open

- These times are from one x86 server. A phone signs rather than checks, and has not been measured.
- Whether bank service keys should become hybrid at the same time.
