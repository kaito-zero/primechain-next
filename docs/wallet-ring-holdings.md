# Ring awards in the wallet (design sketch, 2026-12-30)

Status: **part 1 being built** (2026-12-30): option A, the full list, ring primes in `balance` by default.
The generators (section 3a) are not built into the validators: a separate ring service shows them (section 3b).

## 1. The gap

The founder's HP holds about 78 P of ring 1 primes (2026-12-30, from the follower), all of them the
35% upstream share for main-chain primes it holds that split in ring 1. `primechain-next-wallet
balance` shows none of it. The cause is in the validator, not the wallet:

- The public answer (ACCOUNT, ACCOUNT_PAGE) walks the address's entries in the state store's
  Holdings table (`scanHeld`) and reports `owned()` for each.
- By the rings design (R13, `ring-records.md` section 4) an award is **not written** for its owner:
  owned(X, a) = due(X, a) from the row + net transfers. So an address has a Holdings entry for a
  ring prime only once it has sent or received some of it. Awards that were never moved are
  invisible to `scanHeld`, and so to every wallet that reads the public port.
- The follower's index sees them, because it records every award as an event when it applies the
  row (`dues(x)`). That is why the explorer and the dashboard show them.

The wire format needs no change: each holding in ACCOUNT already carries its ring, prime and index,
and answers already page with a cursor (1,000 holdings per answer).

## 2. Options

**A. An awards list kept by each validator (recommended).** When a block adds a row, the
validator writes (address, ring prime) for every address with a nonzero due(x, a) into a new
local table of the state store, the same list the follower's index builds from `dues(x)`. The
public answer then walks Holdings and this list together, in asset order, with the same cursor.

- Local data only: derived from the blocks, **outside the state root**, so no rule changes, no new
  block field, no reset. Validators that have it and validators that do not still agree on every
  block. It can be built for the existing chain by replaying it (a rebuild of the state store, as
  after a crash).
- Cost (to be measured before building; memory audit rule): one entry per (address, ring prime)
  with an award. Each split row pays its miner, the ring's founder, the Fed fund and the holders
  of q (usually one or two), so about 4 to 5 entries per ring prime. On testnet 9 at height about
  24,700 (24,660 rows of ring 1, a third of them split, so 24,655 ring primes): about 110,000
  entries. LMDB keeps them **on disk**; at roughly 80 bytes each that is about 9 MB, little of it in
  memory. Growth: about 0.36 MB per 1,000 rows per ring, so a ring mined at today's pace for a year
  (about 10 million rows) would need about 4 GB. Fine for testnets; before a public network, the
  smaller form or keeping only awards above a size are the ways to cut it.
- A smaller form, if the measurement asks for it: leave out the founder and the Fed fund (they are
  paid on every row of a ring, so their awards can be walked from the rows without a list), and
  keep only miners and holders below. About half the entries.

Built as a table of its own, **Awards** (state store table 14): address + ring prime -> (empty). Not
in Holdings, because one rule reads Holdings: a payment in pieces takes the payer's ring primes by walking
it (`engine_banks.cpp`), so awards there would change blocks, and old and new validators would disagree.
Awards is read by no rule, only by the public account answer. The entries are written where the follower's
index records ring awards (the ring step of a block, after its payee changes), and a store made before the
table fills it once at startup from the rows it holds (Meta key `awards1`), before replaying later blocks.

**B. Work it out on each request.** For an address, walk the rows of every ring and add what it
is due. That costs the whole chain per request on the public port: the kind of cheap request with
a dear answer that `public-port-protection.md` (rule P5) says the port must not answer. Rejected.

**C. Only followers answer.** Wallets that want ring awards ask a follower's query socket. That
works for us, but not for the HP or any light wallet, which only talk to the public port.
Rejected as the answer, kept as what the explorer already does.

## 3. The wallet

- `balance` shows the main-chain total as now, then one line per ring ("ring 1: 78.22 P in 3,660
  ring primes"), then the sum of all of it. The ring primes are in the same unit as main-chain
  primes (R11), so the sum is meaningful.
- It already pages through up to 200 answers (200,000 holdings), enough for a founder's or miner's
  key on a long ring. It prints a short summary by default; a new flag `--all-holdings` lists every one, as
  today.
- Spending ring primes works already (a transfer checks owned() >= amount); only the listing was
  missing.

The wallet's output (as built): `balance` still lists every holding, now with the ring primes ("holding:
ring 1 prime 100057/0 ..."), then `total:` (main chain, as before), one line per ring ("ring 1: 78.220000 P
in 3660 ring prime(s)") and "total with rings". Payments and fees still use main-chain primes only.

## 3a. Generators

*Not built into the validators (the founder, 2026-12-30): too much for what it adds. Kept as the record
of the idea; section 3b replaces it.*

A ring prime is named by (ring, q, index), but what it *is* is an ideal of the ring, and for a split
q the row records its generator: an element of norm ±q, written in the ring's basis. In ring 1
(basis 1, w, t) the three primes above q = 100,057 are −35 − 27w + 42t, −20 + 42w − 15t and
7 − 15w − 27t. The founder wants the wallet to show them.

- **Where they are.** The ring block that mined q holds the row with its recorded generators (for a
  cubic split row, two of the three; the third is q divided by their product, `cubicRowPrimes`).
  Nothing in the state store points from (ring, q) to that block today.
- **A rows table, local like the awards list.** When a validator applies a row it writes
  (ring, q) -> (shape, recorded generators) into a local table, outside the state root. About 21,000
  rows on testnet 9 at roughly 60 bytes: about 1.3 MB of disk. The awards list and this table are
  built in the same pass and rebuilt together.
- **A public request, RING_ROW.** Up to 64 values of q for one ring in, each row's shape and every
  ring prime's generator out (the omitted one derived). One table read per q, so it is cheap to
  answer; frames and rate limits as for every public request. A new request type, not a change to
  ACCOUNT, so older wallets keep working.
- **In the wallet.** `balance` stays a summary (one line per ring). `holdings --ring 1` lists the
  ring primes with their generators, asking RING_ROW in batches of 64:

      ring 1  q 100057  #0   -35 - 27w + 42t   0.033250 P  (upstream)
      ring 1  q 100057  #1   -20 + 42w - 15t   0.033250 P
      ring 1  q 100183  #0    -6 + 42w - 31t   0.033250 P  (upstream)

  The cause (miner, upstream, founder, Fed fund) comes from the awards list, which knows why each
  entry was written.

## 3b. A ring service instead (the founder, 2026-12-30)

Like the curve service (`curve-service.md`): a program beside the follower, outside the validators, that
answers "what does this ring prime look like": its generator in the ring's basis, its norm, how q splits,
the row's height and miner. The recorded generators are canonical, so it can read them from the ring blocks
or compute them again from q. The site shows ring primes nicely from it (a lookup on Rings live). Design
when part 1 is live.

## 4. Rollout

1. Build A and the wallet change, with tests: an address with awards it never moved is listed;
   paging across Holdings and awards in asset order loses and repeats nothing; the list after a
   rebuild equals the list built block by block.
2. Replay testnet 9 from genesis with the new build (the rule before any rollout that keeps the
   chain): it must reach the same state roots, and its list must equal the follower's index.
3. Roll out one validator at a time (never two down), then the val2 follower, then a new package
   for the HP.

## 5. Decided, and still to measure

1. **The full list**, unless it costs more than 50 MB of disk on testnet 9 (then the smaller form).
   Measured before building, with the rows table, on a copy of the val2 follower's data.
2. **Ring primes in `balance` by default**, one line per ring (the founder's yes, 2026-12-30).
3. **Generators**: shown by a separate ring service, not by the validators (section 3b).
