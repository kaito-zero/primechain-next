# Side chains that join the main chain (sketch, 2026-12-15)

Status: idea agreed in discussion with the founder; a sketch, not decided in
detail, no code. Changes the main chain's genesis, so it waits for a reset.

## The idea

The main chain walks the integers from 2 and carries everything: rings,
banks, notes, the Fed. A side chain walks the same integers from a later
start S, with only mining and transfers. When the main chain's frontier
reaches S, the side chain joins: its primes, ranges and balances become part
of the main chain, and mining continues from the side chain's frontier on the
combined chain, until the next side chain joins.

The record stays complete from 2, finished out of order. Side chains let more
of the number line be certified early and set something up for the future.

Decided (founder, 2026-12-15): side-chain coins are separate coins until the
join, then 1:1. A market between them may exist before the join.

## Why the join can be smooth

- Every prime is an asset with micro-units of equal value (monetary-layer.md,
  "Money"). A side chain's prime p is the asset (0, p, 0), and S lies above
  every main-chain prime before the join, so the asset ids never collide. At
  the join each side asset becomes the main asset with the same id: the 1:1
  conversion is automatic, with no exchange rate and no re-labelling.
- Addresses come from public keys only (addressOfKey), not from the network,
  so the same keys and the same addresses work on both chains. Payloads
  carry network_id, so a side-chain transaction cannot be replayed on the
  main chain.
- After the join the record is complete from 2, so everything that needs the
  chain's primes (ring eligibility, chainPrime) works unchanged.

## Side chain: what it has before the join

- Mining as on the main chain: ranges with divisors, primes with Pratt
  certificates (self-contained, they need no history), rewards per its own
  genesis.
- Transfers and fees. Its own validators and payouts.
- No rings (they need the record from 2), no banks, notes, liens, Fed or FX.
  Keeping the side chain to balances keeps the merge to balances.
- A ceiling: side chain k stops mining at S of side chain k+1, so two side
  chains never overlap.

## The join, step by step

1. The main chain's genesis names each side chain: S, network id, genesis
   digest, validators. The join is a state condition (the frontier reaches
   the prime before the side chain's first prime), never an activation
   height.
2. Main mines up to the seam: the last prime below the side chain's first
   prime, and the composites up to it.
3. Main records "join pending". The side chain's validators see it and
   finalize a closing block: no blocks after it, its tip and state root
   certified by quorum. Mining pauses for these few blocks.
4. Main's join block carries the closing block's certificate and the side
   state at the close. It imports:
   - the side primes into the primes table, all at the join height;
   - balances, as fresh entries at the join height (histories before the
     join never matter to main, because ring rows that pay holders come
     only after it);
   - accounts: public keys agree (same address, same key); nonce = the
     larger of the two;
   - the fee pools, added per asset.
   The supply check of that block allows exactly the imported supply.
5. Mining continues from the side chain's frontier.

## Rings after the join

No issuance happens at the join itself: ring awards come only from ring
rows (one row per main-chain prime, per ring), and the imported primes arrive
with no rows in any ring. Afterwards, every ring open at the join has a
backlog: a row for each imported prime (split, ramified or inert), mined by
ring miners and checked by validators like any row.

The value of those rows decides the issuance. Today a prime is older than a
ring if its block came before the ring's opening block, and older primes pay
only the backlog share (parameter 19, 10%). Dated at the join block, imported
primes would count as newer than every open ring and pay full value, a burst
once millions of rows are mined. Rule (proposed): primes imported at a join
count as older than every ring open at the join, so they pay the backlog
share, exactly like the old primes a newly opened ring catches up on.

The frontier jump also makes many more fields eligible at once (|D| ≤ F²),
but the number of rings that may open per epoch is already capped (κ,
parameter 25), so openings stay paced. No separate ring frontier is needed.

Holders of side-chain primes then take part fully: when a ring splits their
prime, they receive the upstream share of the spin-off. Early side-chain
primes become assets like any other.

## Checking the side chain

- Option A: trust the side chain's quorum certificate on its closing block
  (natural when the same federation runs both).
- Option B: recheck every side block (divisors and Pratt): cheap per block,
  large in volume.
Proposed: A at the join, with B available to anyone afterwards from the
archived side-chain blocks.

## Before the join: the market

Side coins trade like a forward on the main coin: discounted for the wait
and for the risk, drifting toward 1:1 as the join nears. Trading across the
two chains needs atomic swaps (hash-locked payments on both) or the
federation as custodian; the FX desk works within one chain only.

## Choosing S

The main chain reaches about 7·10⁷ in one year and 8·10⁸ in ten at 7.5 s
blocks, about 10¹⁰ in a century; 10¹⁵ is never reached. A side chain should
start where the main chain will arrive within a horizon people care about.

## Testing

On a testnet, choose S a little above the frontier (testnet 3 is near 3.4
million and moves about 1.5 million a day at today's pace, about 160,000 a
day at 7.5 s blocks), so a join happens
within days.

## Open

- S for each side chain, and their reward rates (the Fed's numbers must count
  the supply each join adds).
- Validators of the side chains: the same three servers (only with the
  minimum interval) or separate ones.
- Whether κ needs a lower setting around a join.
- Atomic swaps or custodian for the early market.
- Effort, after the design is agreed: genesis start value, side-chain mode
  (rings and banks off), the join block and import, the age rule for imported primes.
