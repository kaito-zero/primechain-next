# Protecting the public port: connection slots, the closing prime queue and curve checks

Status: a proposal for discussion (2026-12-29). Nothing here is built. Sketch level: the rules and
how they fit the protocol; numbers and details come after the rules are agreed.

## Why

Miners and wallets reach a validator on its public port (9339). Validators talk to each other on
their own authenticated links (9340), and the daemon serves consensus deadlines and validator links
before the public port in every loop turn, so spam on 9339 cannot block consensus messages. It can
still do three things: keep honest miners out, make each validator spend time on junk, and, since
curve work, slow down the building of a block.

## What exists now

| Protection | Where | Value |
|---|---|---|
| Ranges checked on arrival (every divisor, start at the frontier, current tip) | engine `submitRange` | |
| Closing primes: tip, network and signature on arrival; Pratt check (microseconds) | engine | |
| Duplicates dropped by hash; everything tied to the current tip, so no replays | engine | |
| Frames per second per client | [74] | 50 |
| Bytes per second per client | [75] | 1 MB |
| Public connections in all | [76] | 256 |
| Public connections per client | [77] | 8 |
| Waiting submissions per client | [15] | 64 |
| Violations before a back-off, and its length | [78], [79] | 6, 60 s |
| Silent connections closed | `public_idle_ms` | local setting |
| Public reads and checks have their own budget per loop turn | daemon | local settings |

A client is an IPv4 address. A bad divisor, a bad certificate, garbage bytes or going over a limit
is a violation; an honest race (an old tip, a covered gap, a full mempool) is not.

## Weak points

1. **Many addresses.** Every limit is per IP address. An attacker with many addresses gets the
   limits many times over, and every frame still costs a signature check (a fraction of a
   millisecond) on a one core validator.
2. **Slots can be filled.** 256 slots, 8 per address: 32 addresses that send a valid frame now and
   then hold every slot, and honest miners are refused.
3. **Curve items are expensive to refuse.** A closing prime with junk curve items passes every cheap
   check and waits in the queue. Its items are checked only when the validator builds the block
   (by design: only the submission about to be used is checked), at 15 to 40 ms for 4 items at 128
   bits. Nothing limits how many such submissions one miner sends per block, and new keys are free.
   Measured 2026-12-29: junk costs the sender about 1 ms (a signature), the refusal costs each
   validator up to about 40 ms. Bad items never entered a block in the live test, but a flood
   would slow blocks.
4. **Shared addresses.** Honest miners behind one address (a home router, a phone network) share
   one set of limits.

## Proposed rules

The idea under all of them: **who has done real work recently goes first; strangers get a fair but
bounded share.** Under no attack nothing changes for anyone.

**S. Standing.** A miner key has standing if it had a range or a closing prime accepted in the last
W blocks (W to be agreed, for example 1,000). Every validator reads this from the chain it already
holds; nothing new is stored on chain. A connection gains standing once it sends a validly signed
submission from a key with standing.

**P1. Reserved slots.** Most public slots (for example three quarters) are kept for connections
with standing. Strangers share the rest. When the stranger share is full, a new stranger replaces
the stranger connection that has been quiet longest, so no group of addresses can hold the door shut.

**P2. One closing prime per miner per block.** A new closing prime from the same key replaces its
waiting one. Once a key's submission fails its check at a height, the key is ignored until the next
block.

**P3. Check order.** Waiting closing primes are checked in this order: keys with an accepted range
in the current block, then keys with standing, then strangers by arrival. An attacker cannot give
thousands of keys an accepted range in the current block: the gap is small and the first to cover
each number takes it.

**P4. A budget for strangers.** At most K curve checks per block for strangers (for example 32).
Keys with standing are never limited. A new miner gets through whenever there is no attack; during
one, strangers wait a block or two while the chain keeps its pace.

**P5. Cheap checks first inside a submission.** Sizes, formats and "the point is on the curve" cost
microseconds and stop random junk at once; the point multiplication by N runs only after them, and
the check stops at the first bad item. (To confirm in `checkBlock`.)

## How this fits the protocol

- All five rules are **local policy of each validator**: which connections it keeps and in which
  order it checks waiting work. Other validators check a proposed block only for validity, never for
  which valid prime was picked. So no block or submission format changes, no reset and no activation
  height are needed, and the numbers can be local settings first and voted parameters later.
- Standing comes from accepted ranges and primes, which are already on chain, so a validator that
  restarts or catches up computes the same standing as the others.
- Newcomers: the only cost falls on new keys during an attack. No fee, no deposit, nothing charged
  to honest miners in normal times.
- P2 to P5 sit in the curve work code path (`bestPendingPrime`, `checkCurveWork`, `checkBlock`):
  Kaito's area. P1 and S are in the daemon.

## Open questions

1. W, the share of reserved slots and K: starting values.
2. Should a connection without standing also have a lower frame rate than [74]?
3. IPv6: today a client is an IPv4 address. Group IPv6 clients by /64?
4. Wallets: they have no mining standing. Give standing to keys with a recent accepted transfer,
   or keep wallets in the stranger share?
5. Testing: a drill on testnet with the limits lowered (a few slots, a small K) so three machines
   can play the attacker, then the flood of junk curve items with many keys.
