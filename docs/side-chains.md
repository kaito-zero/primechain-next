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

## The seam rule: the join cannot be skipped

Written into the main chain's genesis, not a parameter that a vote can
change: a range or prime at or above S is invalid on the main chain until the
join block exists, and after the seam the only valid next block is the join
block. The main chain never mines the numbers a side chain produced.
Validators who refuse the join cannot carry on without it; they can only halt
the main chain, which is visible and needs a quorum to refuse. Changing the
rule means a reset or a fork, a social decision outside the protocol.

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

## Evidence on side chains (2026-12-15)

The side chains do the per-block and per-number work from the evidence
inventory in `monetary-layer.md`. The main chain keeps the tracks that run
behind the chain, and the rings. Side-chain evidence must carry its own
proofs: the factors it relies on may lie in the gap between the main
frontier and S, where no chain has recorded them.

| # | Work | On side chains? | Notes |
|---|---|---|---|
| 1 | Field records at prime powers | yes | include the factors of p^n − 1 with Pratt certificates (they may lie in the gap) |
| 2 | Supersingular 2-isogeny graphs at prime squares | yes | cheap: ~800 curves at 10^8, ~3,700 at 2·10^9 |
| 3 | Isogeny classes over Q, n per block | yes | conductor windows split by chain, so chains never compete and nothing collides at the join; side chains may use a smaller n |
| 4 | Complete lists by conductor | no, main only | one shared track behind the chain |
| 5 | Byproducts of B (torsion, rank, Sha) | yes | come with 3 |
| 6 | Class groups (C) | no, main only | track behind the chain |
| 7 | Curves over F_p by trace | no | 35 s per prime at 10^8 and growing; a checksum track anyway |
| 8 | Heegner points | no, main only | need C |
| 9 | Ring PID certificates | no | rings open only after the join |
| 10 | ECPP | not needed | side primes up to ~10^10; Pratt is easy there |
| 11 | k side blocks per main block (coupling) | yes, done for main | the main chain accepts a block only after k new side blocks, checked from the side chain's quorum certificates; k = 10 gives ~7.5 s per main block; time relief after T (see Coupling) |

Row 11 is side-chain work done for the main chain: the side blocks, with
their evidence (1, 2, 3, 5), are the main chain's brake.

Measured per block at 10^8 to 10^10: divisor and Pratt checks take
0.04 to 0.5 ms. At the join, the side chain's evidence is imported
along with its primes.

## Coupling: side-chain work as the main chain's brake (proposed)

The main chain may accept a block only after k new blocks of the current side
chain (checked from the side chain's quorum certificates, not redone). Each
chain runs at its own validators' pace (about 0.75 s per block on testnet 3),
so with k = 10 the main chain moves at about 7.5 s per block, the planned
interval, and every main block is paid for by side-chain certification
instead of a clock wait.

- Measured (2026-12-15, the reference miner's own functions, 300 blocks per
  height): a miner's work per block grows from about 0.06 ms at 3·10⁶ to
  about 4 ms at 10¹² (worst block 47 ms); the validator's check stays below
  0.1 ms. Both chains run at the validators' pace, not the miners'. The
  reference miner refuses numbers from 2⁴⁰; side chains above that need a
  faster factoring method (Pollard's rho).
- Fallback: if the side chain makes no progress for some time T, the main
  chain proceeds alone (time relief), and the clock interval applies when no
  side chain is running.
- Ceilings and k must be chosen together: a side chain moving k times faster
  reaches the next start sooner, then the main chain couples to the next side
  chain.
- The chains need separate machines, or the side chain's load slows the main
  chain too.

## Issuance: planned, not explosive

The join creates no money: side coins already exist and trade before it; the
join moves them onto the main ledger. To keep the main supply on plan:

- (a) A side chain's reward per block is the main reward divided by k, so
  total issuance per unit of time is as planned. (proposed)
- (b) Each side chain's reward schedule is fixed in genesis and public; the
  Fed's numbers count it as future supply from day one, and the market prices
  it in. (proposed)
- (c) Optional: imported balances unlock gradually after the join.
- (d) Rings: imported primes pay only the backlog share (above).

The conversion stays 1:1; what is planned is how much a side chain issues.

## Before the join: the market

Side coins trade like a forward on the main coin: discounted for the wait
and for the risk, drifting toward 1:1 as the join nears. Trading across the
two chains needs atomic swaps (hash-locked payments on both) or the
federation as custodian; the FX desk works within one chain only.

## Precedents in other chains (researched 2026-12-15)

No deployed chain does exactly this (pre-mining a later section of a shared
sequence and absorbing it), but each part has a precedent:

- Ethereum's Merge (2022): the Beacon Chain ran separately from December
  2020, then joined the main chain. The switch was triggered by a state
  condition, a terminal total difficulty, not a block height, as our seam
  rule is. Staked ETH and rewards earned before the join stayed locked until
  the Shanghai upgrade (April 2023): a gradual release, like (c).
- Liquid (Blockstream): a federated sidechain of Bitcoin with a 1:1 peg kept
  by a federation of functionaries (multisig): the custodian option for the
  early market, and a reminder of its trust risk.
- Merged mining (Namecoin with Bitcoin, from 2011): one chain's work counted
  by another, verified by proofs rather than redone, like coupling. Its
  history also shows the risk: mining concentrated in a few pools.
- Pre-launch markets (Aevo, Hyperliquid, Bybit, OKX): perpetuals on tokens
  that do not exist yet, converted at launch: the forward market our side
  coins would have.
- Research only: proposals and patents for merging ledgers under a new
  genesis or by consolidating chains that share a genesis; sharded designs
  that split and re-merge chains.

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

- S for each side chain, k, the fallback time T, and whether imported balances
  unlock gradually.
- Validators of the side chains: the same three servers (only with the
  minimum interval) or separate ones.
- Whether κ needs a lower setting around a join.
- Atomic swaps or custodian for the early market.
- Effort, after the design is agreed: genesis start value, side-chain mode
  (rings and banks off), the join block and import, the age rule for imported primes.
