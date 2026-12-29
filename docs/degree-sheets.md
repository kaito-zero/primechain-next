# Degree sheets: adding rings of a new degree (2026-11-25)

**Agreed:** every degree answers the same list of questions (its degree sheet). A degree
is added by a validator vote plus a software upgrade on each validator, with activation
after notice (R4, R2, D12). No smart-contract machine is needed.
**Proposed:** the safety steps and the general sheet below.

## Three layers

| Layer | Contents | Changed by |
|---|---|---|
| Common rules | PID required; only primes of norm q pay, e/n each (R12); computed awards (R13); opening (R5) | protocol upgrade |
| Degree sheet | the answers below, and its checking code | vote, plus upgrade, with notice |
| Parameters | sizes, limits, rewards (`protocol-parameters.md`) | vote with notice |

## The sheet

Degree 2 is agreed (`extension-certificates.md`, `ring-records.md`). Degree 3 and the
general sheet are **proposed**, tested in `experiments/degrees/` (Python, not engine code).

| # | Question | Degree 2 | Degree 3 (proposed) | Any degree n (proposed) |
|---|---|---|---|---|
| 1 | Unique name | D | reduced binary cubic form (a, b, c, d) | hash of the certificate, with the duplicate test below |
| 2 | Full ring of integers | D fundamental, Z[ω] | table of the form; Pohst–Zassenhaus test at each p with p² dividing D | multiplication table on a basis with e₀ = 1; the same test |
| 2b | Is it a field? | D is not a square | the form has no rational root | irreducible characteristic polynomial of a generating element |
| 3 | Signature, Minkowski bound | √D/2 or (2/π)√abs(D) | sign of D; 2√D/9 or 8√abs(D)/(9π) | signature of the trace form; (n!/nⁿ)(4/π)^r₂ √abs(D) |
| 4 | Eligibility | abs(D) ≤ F² | abs(D) ≤ F² | abs(D) ≤ F² (the bound is then below F) |
| 5 | Galois, subfields | Galois, none | usually not Galois, none | from the certificate, optional automorphisms |
| 6 | Generator, norm | c₀ + c₁ω | three integers on 1, ω, θ; determinant | n integers; determinant |
| 7 | PID certificate | generators up to the bound | a generator of every prime of norm ≤ bound | the same; the residue degrees give the number required |
| 8 | Padding | not shortened by ε or 1/ε | length cap from the listed units | the same cap |
| 9 | Splitting types | 3 | 5: PQR; P·Q (norms q, q²); inert; P²Q; P³ | by residue degrees |
| 10 | Label of a prime of norm q | root r of f mod q | values of (1, ω, θ) mod q | values of the basis mod q |
| 11 | What pays | norm q | norm q | norm q |
| 12 | Generators per row | 1 | one per prime of norm q; with all three, two suffice | the same; with all n, n − 1 suffice |
| 13 | Awards below | main chain only | main chain only | open PID subrings (R11); non-PID subrings are skipped |
| 14 | Limits | 256 KB certificate | same | same; row checks grow with n |

Notes:

- **Labels are one rule for all degrees.** The map O → F_q with the ideal as kernel is
  given by its values on the basis. For quadratics these are (1, r). It also works where a
  polynomial mod q has too few roots. Assets (ring, q, i) are ordered by label.
- **Cubic form:** ωθ = −ad, ω² = −ac + bω − aθ, θ² = −bd + dω − cθ. Reduced forms give
  exactly PARI's 370 cubic fields with abs(D) ≤ 2209.
- **2b and 3 are needed for safety:** residue degrees cannot prove that biquadratic rings are
  fields, and a wrong signature gives too small a Minkowski bound, which could admit a
  non-PID.
- **Length cap:** every coefficient of a generator has at most bits(q)/n + the sum of the
  lengths of the listed units (the longer of u and 1/u) + a margin. The unit rule of
  degree 2 fails with two or more units. With no margin, 9 of 7,378 generators were above
  it, by less than a bit. **Open:** a proof that a margin always suffices, and that the
  listed units have full rank.
- **Open:** how miners find generators, large discriminants, byte formats.

## Degree 3 in the engine (stage 1 built 2026-12-29)

The founder chose to open cubic rings next, real cubics first (2026-12-29). Stage 1 is the checker
as pure functions, with no engine state and nothing wired into blocks:
`next/include/primechain_next/rings_cubic.hpp`, `next/src/rings_cubic.cpp`. It is ported function
by function from `experiments/degrees/degree.py`, restricted to degree 3, which removes the general
machinery: the sign of D gives the signature, and a cubic is a field exactly when its form has no
rational root.

`verifyCubicCertificate` (certificate type 2) checks, in this order:

1. sizes of every integer (parameter CertificateIntegerBytes);
2. the form is reduced (Belabas's conditions, as `forms.py`), so it is the ring's only name, and D,
   computed from the form, is not 0 and is eligible, abs(D) <= F^t;
3. the factorization of abs(D): increasing primes, each prime by the chain's oracle, product abs(D);
4. a field: a prime w below 1000, not dividing a, modulo which the form has no root (the checker
   finds it; a rational root s/y has y dividing a, so it would give a root mod w);
5. the full ring of integers: Pohst-Zassenhaus at every p whose square divides D;
6. a PID: for every chain prime p up to the Minkowski bound, a generator of each prime ideal above p
   of norm at most the bound (an inert pO needs none), each shown to generate a prime ideal of the
   stated degree, no ideal twice, nothing missing, nothing above the bound;
7. units: two for D > 0, one for D < 0, each of norm +-1 and not +-1.

The multiplication table is derived from the form, so there is nothing in it to trust.
`checkCubicRow` checks one mined row: a generator for every prime of norm q, each with norm +-q and
a ring map to F_q; it returns each prime's label (the values of 1, w, t mod q) and its ramification
index. `cubicRingId` = hash(type 2, degree 3, a, b, c, d).

Three choices made while building, for the founder to confirm:

- **The field test (step 4) has a fixed search limit of 1000.** Among the 376 fields below the
  largest witness needed is 41 (101 need 2, 85 need 3, 87 need 5). By Chebotarev's theorem a third of all
  primes have no root for a non-Galois cubic and two thirds for a cyclic one, so, treating primes as
  independent, a field with no witness below 1000 is about one in 10^29. Such a field would be
  refused, never wrongly admitted.
- **The Minkowski bound is exact,** with the same enclosure of pi^2 as degree 2 (for D > 0 it is
  4D < 81 x^2 in integers, and equality can happen when D is a square). `degree.py` used
  333/106 < pi, a slightly larger bound. No generator in the PARI data falls between the two.
- **Units are checked for count and norm only.** That they are fundamental, or at least of full
  rank, is still open (row 8 above). They feed only the length cap, which is therefore measured and
  not enforced.

Tests (`ctest -R next_cubic`, vectors `experiments/degrees/cubic_vectors.txt` from `to_vectors.py`
over `cubic.txt` and `realcubic.txt`; the six large real fields were moved from PARI's basis to
their reduced form's basis, each table checked to equal the form's exactly):

| Test | Result |
| --- | --- |
| `next_cubic_fields` | 317 certificates accepted: 72 real (6 with D from 9·10^4 to 3.2·10^9), 245 complex; ring IDs distinct |
| `next_cubic_nonpid` | the 59 non-PIDs refused for missing primes |
| `next_cubic_forms` | 58 reduced forms with a rational root refused; 126 non-maximal forms refused as not maximal; 107,780 forms equivalent to a reduced one (words of length 4 in GL2(Z)) are not reduced |
| `next_cubic_rows` | 5,389 rows with 4,580 generators, every label and ramification index equal to `degree.py`'s |
| `next_cubic_corrupt` | 19,354 of 19,354 tampered rows and certificates refused (a changed coefficient, a prime missing, an associate as an extra prime, a generator repeated, a changed form or factorization, a generator missing, twice or above the bound, a non-unit, a missing unit); 3,588 associates in place accepted with the same labels |

On val1 (one core, the chain running beside it): 4.3 ms per certificate on average and 0.24 ms per
row. The large real certificates: 6 ms at D = 3.3·10^5 (34 generators), 32 ms at 7.6·10^6 (121),
0.47 s at 1.9·10^9 (1,247) and 0.58 s at 3.2·10^9 (1,502), growing about as sqrt(D). Length cap:
7 of 4,580 row generators are above it with no margin, none with 1 bit.

### Stage 3: rows, segments and encodings (built 2026-12-29)

How q splits follows from the residue degrees alone, since the e f add up to 3:

| Row type | Code | Primes above q | Paid (norm q) | Generators recorded |
| --- | --- | --- | --- | --- |
| inert | 0 | one of norm q^3 | none | 0 |
| split | 1 | three of norm q | 3 | 2, the third derived |
| partial | 2 | norms q and q^2 | 1 | 1 |
| ramified P^2 Q | 3 | two of norm q | 2 | 1 (P, e = 2), Q derived |
| ramified P^3 | 4 | one of norm q | 1 | 1 |

When every prime above q has norm q, their generators multiply, with the exponents, to q times a
unit, so the last generator is q divided by the product of the others: q h'/N(h), with h' the
adjugate of h (h' h = N(h)), an exact division that `expandCubicRow` checks. Recorded generators are
canonical, so that one row has one encoding up to units: in a split row the two primes with the
smallest labels, in label order, and the derived prime must have the largest label; in a P^2 Q row
the generator of P. This removes one generator in six on average.

- Segments (`CubicSegment`, `checkCubicSegment`): the same rule as degree 2 (R7), a paid row being a
  row with a prime of norm q. Row types take 4 bits each, two to a byte, the unused half of a last
  byte zero; then the recorded generators, three signed integers each, at most 2 · SegmentPaidRows
  of them, each coefficient within GeneratorBytes (parameter 65). New assets are (ring, q, i) with i
  in label order, each with e and its label (the images of w and t in F_q).
- Certificate encoding: version, type 2, a, b, c, d (signed), the factors of abs(D), the generators
  (p, then the element), the units (at most two). Strict: no trailing bytes, no negative zero. The
  certificate size limit (CertificateBytes, 256 KB) is checked in `verifyCubicCertificate`.

### Stage 4: cubic rings in the engine (2026-12-29; awards agreed with the founder the same day)

- **Awards: R11 to R13 unchanged** (founder, 2026-12-29). Each prime of norm q issues e times the
  ring prime value v (A4); primes of norm q^2 or q^3 issue nothing. A cubic field has no quadratic
  subfield, so below every new prime lies only q: of the 35% upstream all goes to the holders of q.
  Split rows issue 3v, P^2 Q rows 2v + v, P^3 rows 3v, partial rows v, inert rows nothing. On average
  a row issues v, as in every degree (R12: one fixed point on average).
- **Assets are (ring, q, i), i in asset order:** larger e first, then by label. So a P^2 Q row lists
  P first, and the e of every prime follow from the row type alone; the ledger needs no labels.
- **Parameter 99 (code id 86), the highest ring degree,** 2 at the start. A cubic reveal under 2 is
  matched and forfeited ("cubic rings are not open"). A new parameter changes the parameter table,
  so this arrives with a testnet reset.
- **The ring record** keeps the form and the certificate's units (type 2 only); quadratic records
  are written exactly as before.
- **Ring works and ring blocks of version 2** carry cubic segments (the stage 3 body); version 1
  stays quadratic, so batches still decode without state. The engine refuses a version that does
  not match the ring's certificate type.
- **Mining:** `cubicMineRow` (not consensus code) finds the ring maps O -> F_q from the roots of the
  characteristic polynomial of w mod q, reduces each prime's lattice (LLL in the T2 form of the
  ring's embeddings), and tries short vectors: one of norm q is the generator; one of norm q m has
  the small primes of m divided out with the certificate's generators. The result is checked with
  `expandCubicRow` before it is used. `ring-mine --cubic FILE` and `ring-open --cubic FILE` take
  certificates in hex.
- Tests: `next_cubic_mine` (every PARI row reproduced, then rows near 10^9 and 10^12),
  `next_cubic_engine_gate` and `next_cubic_engine_mine` (both rings opened, rows, e, issuance,
  refusals, replay).

Not yet built: query and wallet display of cubic ring primes, complex cubics with certificates
above 256 KB, and the rollout (all validators ready, then a reset with parameter 99). Complex cubics come after real ones: their certificates pass the 256 KB limit
from abs(D) of about 9·10^8.

## Rings inside rings (B, proposed 2026-11-26)

Example: K = Q(⁴√2), from x⁴ − 2 (a PID, D = −2048, not Galois) contains Q(√2). At q = 7,
K has two primes of norm 7 and one of norm 49; Q(√2) has two primes of norm 7, with roots
3 and 4. **Both norm-7 primes of K lie over the same prime of Q(√2), and which one depends
on how Q(√2) sits inside K:** √2 ↦ x² puts them over root 4, √2 ↦ −x² over root 3. Both
are valid. The same happens at 23, 31, 47, 71 and 79 (tested with PARI).

Award flow for one prime X of K (R11): miner 50%, founder 15%, 35% upstream. With Q(√2)
open, the Q(√2) prime under X receives the 35%; its holders keep 17.5% and pass 17.5% to
the holders of 7. The other Q(√2) prime over 7 receives nothing from this row. In
Q(ζ8) = Q(i, √2) at q = 17, each prime of K lies over three primes, one in each quadratic
subring: each receives 11.67%, keeps 5.83%, and 17 receives 3 × 5.83% = 17.5%.

**This is one subring with two possible names,** not two subrings: x² and −x² generate the
same elements. Q(√2) has a symmetry (√2 ↔ −√2) that swaps its two primes over 7, and
nothing in K prefers one name. Genuinely different subrings also occur (a cubic ring sits
in three different ways inside the degree-6 ring that contains all three of its versions).

Rules (agreed 2026-11-26):

1. **Every way of fitting in counts, with an equal part** (as R11 already says). In the
   example each of the two Q(√2) primes over 7 receives 8.75% of each new prime and 7
   receives 17.5%. A genuine tie is split; nobody chooses who is paid. For genuinely
   different subrings this is the same as counting each once.
2. **Links are recorded with all ways,** as the images of the subring's basis in K.
   Validators check that each is a ring map and that the list is complete (method to be
   tested). If the subring is already open, the certificate of K carries the link;
   otherwise **anyone may submit it later**, with a normal fee. Awards use it from the main
   block that includes it, never before; until then the subring is skipped (R11).
3. Labels go down directly: the label of X restricted to the subring's basis.

Checked (`experiments/degrees/twice.py`): in x⁴ − 2 over Q(√2) (666 new primes, q < 5000)
and in Q(ζ8) over its three quadratic subrings (644 new primes), each new prime passes
exactly 35% down, less at most 2 units of rounding, and only to primes over the same q.
No prime is counted twice.

## Activation (proposed)

1. The proposal names the sheet, its test vectors and the exact code commit (by hash).
2. Validators vote (A3-2). A passed vote alone does not start anything.
3. Each operator upgrades, **one validator at a time**. The new code stays off.
4. The validator runs the test vectors. Its "ready" message (as for new validators, A3-3)
   carries the hash of the results. Equal results are required from all active
   validators, or the degree does not activate.
5. At the activation height the degree opens. Before it, blocks with such rings are
   invalid.

Reasons and consequences:

- **The same result everywhere:** exact integers only, no floating point, bounded work.
- **A validator without the code stops** at the first block with such rings, since ring
  money is in `state_root`. With three validators and quorum 2, one laggard leaves no
  spare. Hence "all ready", not only a quorum. (If one validator refuses forever, it has
  to be removed by vote first.)
- **Old rules stay in the code,** by height, so that a replay gives the same chain.
- **A faulty checker:** emergency pause of the degree (R2, per ring today; per degree to be
  added). Units already issued are not taken back.
- Miners, wallets and explorers must upgrade too.
- Trial on a test network first.

## General sheet (proposed)

One checker for any degree: polynomial, integral basis with proof of maximality,
generators by coefficients, norm by determinant. Then a degree could be enabled by a vote
on limits, without new code. Special sheets (quadratic, cubic) stay shorter and faster.

**Duplicates** (15 pairs of equal discriminant were told apart by a prime at most 43):
a new ring is compared only with open rings of the same degree and
discriminant. If some prime q below a limit splits differently in the two, they are
different. Otherwise it is refused as a duplicate. No ring can enter twice. Up to degree 6
different fields always differ at some prime (Perlis; to be checked); from degree 7 a few
pairs look alike, and the second of them is refused.
