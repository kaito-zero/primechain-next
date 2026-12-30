# The curve service and the curve page (design sketch, 2026-12-30)

Status: **agreed** (2026-12-30). Built after the governance page, in the order of section 6.

## 1. Why a separate service

Each block keeps its curve work items (`AcceptedPrime.curve_items`: curve index, trace, point, the
factorization of N = q + 1 − t), but nothing shows them. Showing them needs work the chain does not
store: each height's field prime q and each curve's coefficients a and b have to be recomputed, and
statistics over the whole chain have to be remembered.

The founder's concern (2026-12-30): that recomputing and remembering would add load and problems to the
validators and the follower. So **none of it goes into the chain's programs.** A separate program, the
curve service, does all of it, in its own process with its own files, and can move to another machine.

## 2. What it is

- **`primechain-next-curves`**, a client program like the explorer. It links the same curve work code
  the validators run (`curvework::fieldSeed`, `fieldPrime`, `curveSeed`, `curveCoefficients`,
  `checkItem`), so its q and its curves are the chain's by construction, and it checks every item again
  as it goes.
- **Input:** blocks from a follower's existing block query (`BlockRequest` with `full`). **No change to
  the follower or the validators.**
- **Its own state:** one small file of results per block (q, the curves, their traces and factors,
  checked yes or no), and a statistics file it updates as it goes: curves counted, traces, factor primes
  (distinct ones on disk, not in memory), the largest proven, field size over time. It catches up from
  genesis on its first run (about 20,000 blocks on testnet 9) and then follows the tip.
- **Where:** first beside the val2 follower, under the same memory cap as our other helpers. Later on a
  separate machine with its own follower (about 40 MB of memory), so it is not on a validator's host at
  all.

## 3. How the page gets the data

1. **Now: published files.** Every 2 minutes the service writes `curves.json` (the latest blocks in full,
   and the running statistics) and the dashboard publisher uploads it with the other files. The page
   reads only that file: no open port, no load from visitors, nothing new on a validator's host to attack.
2. **Later: lookup on demand** for any block in history, once the service runs on its own machine, behind
   a cache (each block is computed once and then served from its file) and a rate limit per visitor.

## 4. The curve page

A new live page, `curves.html`, in the Live bar, linked from Additional work:

- **The latest block's work:** the height's field prime q, each curve y² = x³ + ax + b, its number of points
  N = q + 1 − t, the point P, and the factorization of N with each factor prime.
- **Hasse's window:** for each curve, a bar from −2√q to +2√q with its trace t marked, to show that the
  count of points sits in a narrow window around q + 1.
- **The distribution of traces:** a histogram of t / (2√q) over every curve the chain has counted, against
  the semicircle the theory predicts for random curves (the Sato–Tate shape).
- **Over time:** field size, curves counted, factor primes proven, the largest factor so far.
- **What "counting points" means:** the same kind of equation over a small field (a prime below 100), where
  every point can be drawn, with its count, beside the real one whose points are far too many to draw.

## 5. What it is not

- The factor primes stay evidence, not assets: no new money (rejected 2026-12-28 for forward primes).
- The service has no keys, signs nothing and sends nothing to the chain.

## 6. Order of work

1. The service with tests: q and the curves equal what the validator's checker uses; every stored item of
   a test chain checks again; the statistics after a rebuild equal those built block by block.
2. Run it beside the val2 follower and measure its disk and memory on testnet 9 before publishing.
3. `curves.json` in the publisher, then the page, as an unlinked preview first.

## 7. Decided (2026-12-30; the founder left these to me)

1. **No separate machine yet.** It is only needed for lookup on demand. The service starts beside the val2
   follower; a new droplet costs money, so it waits for the founder's yes when lookup is wanted.
2. **A public data set: yes,** once the service runs: every block's curves, one file per 10,000 blocks,
   with q, a, b, the trace, the point and the factorization, so anyone can study the curves the chain has
   counted.
