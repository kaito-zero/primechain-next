# Ring awards in the wallet (design sketch, 2026-12-30)

Status: **sketch, for the founder's review.** No code until it is agreed.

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
  of q (usually one or two), so about 4 to 5 entries per ring prime. On testnet 9 today (about
  16,000 rows, 48,000 ring primes): about 230,000 entries. LMDB keeps them **on disk**; at roughly
  80 bytes each that is about 20 MB of disk per ring per 16,000 rows, little of it in memory.
- A smaller form, if the measurement asks for it: leave out the founder and the Fed fund (they are
  paid on every row of a ring, so their awards can be walked from the rows without a list), and
  keep only miners and holders below. About half the entries.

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

## 4. Rollout

1. Build A and the wallet change, with tests: an address with awards it never moved is listed;
   paging across Holdings and awards in asset order loses and repeats nothing; the list after a
   rebuild equals the list built block by block.
2. Replay testnet 9 from genesis with the new build (the rule before any rollout that keeps the
   chain): it must reach the same state roots, and its list must equal the follower's index.
3. Roll out one validator at a time (never two down), then the val2 follower, then a new package
   for the HP.

## 5. Open questions

1. Measure first, then choose between the full list and the smaller form (section 2). Suggested: the
   full list, unless it costs more than 50 MB of disk on testnet 9.
2. Should `balance` show ring primes by default, or only with a flag? Suggested: by default, as
   one line per ring.
