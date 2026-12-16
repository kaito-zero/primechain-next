# Bank drill on testnet 3 (2026-12-15): results and proposed fixes

Status: drill done; fixes 1 to 4 agreed by the founder (2026-12-15). All of them change
which blocks are valid or what clients see, so they go in at the next testnet reset (no activation
heights).

## What ran

Two banks (A and B) founded on testnet 3 with drill keys, funded from the val1 testnet miner key.
Parameter 83 was lowered from 1,000 P to 30 P by a vote of two validators (see "Founding a bank with
many primes" in `monetary-layer.md`; tool `experiments/drill/gov_vote.cpp`). Scripts and logs on val2
in `/var/lib/pcnext/drill/bank-*`.

| Step | Result |
|---|---|
| Founding, waiting (1,000 blocks), activation | passed; 0.93 P of Fed shares paid in per bank |
| Deposits | passed; 10% to the reserve account in the same transaction |
| Interest, one 100-block period | passed, exact to the micro-unit (100% and 5% a year) |
| Redemption settled by the bank | passed |
| Redemption left unpaid | passed: paid from the reserve in the first block after the deadline; frozen and unfrozen in that block |
| Reserve release | passed: 1 P refused (below ρ), 0.4 P allowed |
| Deposit rate cut | passed: announced, applies at a 100-block boundary at least 1,000 blocks away |
| Reserve top-up at a boundary | passed: 0.8 P from the operations address |
| Interbank note, rate, discount rate | ran, but see fix 3 |
| Fed loan, repayment | passed: owed 1.206115 P (amount plus 6.20% for 345,600 blocks), repaid, pledge ended |
| FX: customer buys currency | failed, see fix 2 |
| FX: customer sells, bank pays primes | refused at inclusion, correctly: the drill quoted 4,000 BTC (the wallet reads `--amount` in whole coins), above the 1 BTC open position allowed before a price (parameter 75). Found only by reading the code (fix 1) |
| FX fill, refund, dispute; Fed loan default | not reached |

Also found: the founding limit (already written up and pushed, 042266e), and on the wallet side a sent
log shared across networks (a nonce from an older testnet left a gap), `fx-quote` and `fx-orders`
demanding `--connect` (fixed), and `--amount` in whole coins not stated in the usage (fixed).

## Fix 1: a transaction refused at inclusion must leave a trace

**What happened.** Submission checks only the form and signatures; the state (balances, limits, the
bank's records) is checked when a proposer builds a block. A transaction that fails there is left out
of the block. Nobody is told, the reason is written nowhere, and its nonce stays unused, so every later
transaction from the same key waits behind it for ever. It happened three times in the drill (a
reserve release over ρ, two FX locks below the minimum) and each time it took editing the wallet's
sent log by hand.

**Proposal: include it as refused.** A transaction that passes submission and then fails a state check
is still included in the block, marked refused with a reason code:

1. The nonce is used and the fee is paid (from the fee holding named in the transaction), nothing else
   happens. Later transactions from the key are no longer blocked, and refusals cost a fee, so they
   cannot be used to fill blocks for free.
2. If even the fee cannot be paid (the fee holding is gone), the transaction is dropped as now. This is
   the rare case, and the wallet reports it as "dropped: fee holding spent".
3. The reason is a code from a fixed list per transaction kind (for example "below ρ", "FX lock below
   parameter 74", "position limit"), so blocks stay small and the text lives in the clients.
4. The follower indexes refusals: `wallet tx HASH` and `wallet pending` show "refused at height H:
   reason", and the wallet drops the entry from its sent log by itself.

Alternative considered: validators keep refusals in memory only, answered on the public port. It
changes no block format, but a restart forgets them, a client must ask the right validator, and the
nonce gap remains. Not recommended.

### Fix 1: design (2026-12-16, for review)

**How it works today** (`engine.cpp`, building a block). The proposer takes every waiting transaction
as a candidate and applies them in order: transfers, ring commits, ring payee changes, notes, banks,
governance. One that fails is skipped and is also gone from the waiting list. Replaying a block, any
transaction that fails makes the whole block invalid.

**The change.**

1. **A mark in the block, no reason code.** The block keeps its lists as they are and adds one list of
   refusal marks: (section, position) for each transaction that is included as refused. That is a few
   bytes per refusal. The reason is not put in the block: every follower replays the blocks and gets
   the reason text from its own check, so the wording can change between versions without touching
   consensus, and no table of codes has to be kept. This replaces point 3 above.
2. **What a refusal does.** The fee is taken from the fee holding the transaction names and the nonce is
   used. Nothing else changes.
3. **When the proposer marks one.** Only when the transaction's form and signatures are good, its nonce
   is exactly the next one, the check fails on the state, and the fee holding can pay. A nonce further
   ahead is not refused: the transaction waits for the ones before it, as now. If the fee cannot be paid
   (the holding is spent, or the address is arrested), it is dropped as today.
4. **What other validators check.** Replaying a block, a marked transaction must fail its state check
   and must be able to pay its fee; an unmarked one must pass. So a proposer cannot refuse a good
   transaction to harm someone: the block would be invalid. Which check fails is not compared, only that
   one does.
5. **Which transactions.** Transfers, ring commits, ring payee changes, notes and bank transactions (all
   of them carry a nonce and a fee). Not governance: votes and ready messages come from validators,
   carry no fee and use no nonce.
6. **Limits.** A refused transaction counts against the block's caps like any other, and it pays its
   fee, so refusals cannot fill blocks for free.
7. **Clients.** The follower stores, per refused transaction: its hash, the height and its own reason
   text. `wallet tx HASH` shows "refused at height H: reason"; the wallet removes refused and included
   transactions from its sent log by itself (no more editing by hand), and `balance` shows the next free
   nonce. The explorer shows refusals in `block H --full`.
8. **Network separation in the sent log.** Done in the same change: the sent log gets the network in
   its name, so a nonce from an older testnet no longer leaves a gap (found in the drill).

**As built (2026-12-16, approved the same day).**

- `Block::refused` and `PrimeContents::refused`: (section, position) marks, section 1 transfers, 2 ring
  commits, 3 notes, 4 banks; block section tag 3 and consensus value marker 4, present only when there
  are marks; the marks are one more leaf of `transactions_root`.
- `Engine::closeAccepted`: one rule for the four lists (`settle`); `Engine::chargeRefusal` takes the fee
  (a ring commit's fee is parameter MinFee in its deposit asset) and sets the nonce, after every check.
  The proposer does not refuse a note that a waiting issue or endorsement may still make valid.
- **Changed from the design:** ring payee changes carry no fee, so recording their refusals would let
  anyone fill blocks for free; they stay as they were (left out). Point 5 above is narrowed to
  transfers, ring commits, notes and bank transactions.
- **Simpler than the design:** the wallet needs no sent-log cleaning. A refusal uses its nonce on the
  chain, and the wallet already picks nonces above the chain's.
- Follower: `txs.ix` frames of refused items end with a flag and the reason (frames of applied items are
  unchanged); the ITEM answer carries `refused` and `reason`. Wallet: `tx` prints "refused at height H:
  reason", `pending` lists the refusals among the last 20 transactions sent, `ring-open` stops on a
  refused commit, and the sent log is `KEY.NETWORK.sent.log`. Explorer: `block H --full` lists the marks.

**Not changed.** Form and signature checks at submission stay as they are: a transaction that fails
them is answered at once and never reaches a block.

**Size.** About two days of work: the block encoding and replay, the proposer, the follower index, the
wallet, and tests. It changes the block format, so it goes in at the next testnet reset.

## Fix 2: a minimum amount must be reachable within the asset limit

**What happened.** An FX lock (the customer buys currency) must be at least parameter 74 (10 P), but a
lock may carry at most 16 assets. Mined holdings are about 0.5 P per prime, so a lock holds at most
about 8 P: no ordinary customer can buy. The refusal text ("an FX trade names the bank, a known
currency, ...") did not say why. Founding had the same shape (1,000 P against 64 assets).

**Proposal.**

1. Parameter 74 goes back to its name: the smallest trade that counts as a **price sample**. Any lock
   above the minimum fee is allowed; only trades of at least parameter 74 feed the valuation price.
2. The asset limit for FX money is raised from 16 to 64, the same as notes (`kMaxNoteMoney`).
3. A general rule for the parameter bounds: every minimum in P must be reachable with holdings of about
   0.5 P within the asset limit of its transaction (minimum ≤ limit × 0.5 P). The parameter checks
   refuse a vote that breaks it.
4. Refusal texts name the limit that was hit ("at most 16 assets", "at least parameter 74").

## Fix 3: the interbank rate from short notes

**What happened.** The sample rounds the note's gain to whole basis points first and turns it into a
yearly rate after (`engine_notes.cpp`). A note of 2 P repaying 2.0001 P after 3,000 blocks gains 0.5
basis points, rounded to 0, so a loan at about 7% a year counted as 0%. With one such sample the
interbank rate read 4.20% (the median of 0% and 8.4%) instead of 8.4%.

**Proposal.** Compute the gain in parts per million and annualize before rounding: gain_ppm = (total −
price) × 10⁶ / price, capped at 10⁸ (10,000%); yearly_bp = gain_ppm × blocks per year / (term × 100),
capped as now at 1,000%. All products stay below 2¹²⁸. The same note then gives 700 bp (7.0%).

The wallet should also tell "no samples yet" from a rate of 0.00%; today both print "none yet".

## Status of the fixes (2026-12-15)

- Fix 3 built: `interbankSample` in `banks.cpp`, tested with the drill's two notes (7.00%, 8.40%).
- Fix 2 built: FX money up to 64 assets; any lock allowed, parameter 74 only picks price samples. The
  rest built 2026-12-16: the parameter-bounds rule (point 3) and the "no samples yet" display (see
  "As built" under fix 4).
- Founding rule (monetary-layer.md) built 2026-12-16: shares declared, capital checked at the operations
  addresses, Fed shares taken from them; tests pay the capital in by transfers first.
- Fix 1 built 2026-12-16 (see "As built" under fix 1).
- Fix 4 built 2026-12-16 (see "As built" under fix 4). It found fix 5, agreed and built the same day.

## Fix 4: tests with realistic holdings

The unit tests passed while the drill failed because they give founders and customers a few large
holdings. A test fixture with holdings of about 0.5 P per prime (as mining produces) would have caught
the founding limit and fix 2. Proposed for every money test from now on.

### As built (2026-12-16)

- **Fix 4.** A new test, `next_banks_real`, runs a bank at the starting parameters (1,000 P of capital,
  10 P for an FX price sample) with mined holdings only. A prime pays 1 P in all, so no address holds
  more than 1 P of one asset; the test checks that first. In the test's mining one miner often both
  covers a gap and closes the prime and so holds all 1 P of it, so the test takes at most 0.5 P from
  any one asset, as testnet holdings are. Then, with every payment put together from many assets: the founders pay in 1,000 P by transfers and found the bank; a customer deposits 50 P;
  the bank settles a 20 P redemption; the bank buys 0.1 BTC for 10 P (the first price sample); the
  customer locks 10 P to buy 0.1 BTC, the bank fills it, and the primes go to the bank when the dispute
  window ends (the second sample). A 65-asset FX trade is refused. The settlement and the lock each
  need more than 16 assets, so the old FX limit would have failed here as it did in the drill. The
  older bank test keeps its small amounts: it checks the rules, this one checks the amounts.
- **Fix 2, point 3.** `checkParameters` refuses a table (at genesis, at a proposal and when a vote
  takes effect) where a minimum cannot be reached with holdings of 0.5 P within its transaction's
  asset limit: parameter 88 (FX price sample) and parameter 49 (smallest Fed loan; a repayment pays
  the whole loan in one money list) at most 64 × 0.5 P = 32 P; the ring deposit plus the minimum fee
  at most 0.5 P (one asset pays both). Founding capital (parameter 83) needs no bound: it is paid in
  by transfers. The starting values pass (10 P, 1 P, 0.1 P).
- **Fix 2, the display.** The banks query answer carries the number of interbank samples (an
  optional trailing field, so older wallets still read it). `wallet banks` prints "no samples yet",
  or the rate with "(median of N samples)"; the JSON has `interbank_samples`.

## Fix 5 (agreed and built 2026-12-16): payments above about 32 P in one transaction

**What fix 4 found.** A prime pays 1 P in all, so one asset never holds more than 1 P, and a mined
holding is about 0.5 P or less. A money list carries at most 64 assets. So any transaction that pays
with a money list pays at most 64 P, and in practice about 32 P. Transfers are not affected (up to
1,000 outputs). Two bank transactions must pay an exact amount in one list:

- **Settle** pays a redemption in full. A customer may redeem any amount of their deposits, so a
  redemption above about 32 P cannot be settled: the deadline passes, the reserve pays and the bank is
  frozen, through no fault of its own.
- **Repay** pays a Fed loan in full. With 1,000 P of capital the paid-in Fed shares are 30 P and the
  loan limit is 10 times that (parameter 69), so loans up to 300 P are allowed but only those under
  about 32 P can be repaid.

The same ceiling, less harmful, applies to a note's price, a note payment, an auction bid and an FX
trade. A note payment can already be partial, and an FX trade can be split. A note's price cannot be
split, so a loan above about 32 P needs several notes. An auction bid cannot be split either.

**Proposal.** Settle and Repay name only the amount, and the chain takes the primes from the bank's
operations addresses, as it already does for the Fed shares at founding, reserve top-ups and a
reserve-paid redemption (`moveMain`). No money list, no ceiling, one transaction. The check at
inclusion is that the operations addresses together hold the amount (plus the fee, if the signer is
one of them). For the note price, payments, bids and FX trades: keep the money lists for now and note
the ceiling, unless you want the same "amount only, the chain picks" form there too. That changes
more transactions and the wallet, and is the bigger step.

This changes what valid blocks contain, so it waits for the next testnet reset, like the other fixes.

**As built (2026-12-16, approved the same day).** Settle and Repay carry no money list (one that
does is refused when sent). At inclusion the bank's operations addresses, arrested ones left out,
must hold the amount plus the fee together ("the operations addresses hold less than the
redemption" / "... than the loan owes"); then the chain moves the amount from them in role order
(`payFromOperations`, built on `moveMain`). The wallet's `bank-settle` and `fed-repay` plan only the
fee. `next_banks_real` now settles a 40 P redemption (more than 64 holdings of 0.5 P) in one
transaction and checks the refusal when the operations address holds 5 P against 9 P owed. Note
prices, note payments, bids and FX trades keep their money lists and the ~32 P ceiling.

## Still open

- The FX customer-sells refusal is explained (4,000 BTC above the pre-price cap): a drill input error, not a chain bug.
- FX fill, refund and dispute, and a Fed loan default (term 345,600 blocks): next drill.
- The chain slowdown from 17:48 UTC on 2026-12-15 is explained (2026-12-16): an outside miner (provider
  pcpq1_3916fc98…, connected from one outside IP to all three validators) supplied most submissions and
  disconnected from all three at 17:48:41. Our three miners submit every 4 s each (`--period-ms 4000`),
  so round 0 often has nothing to propose and waits for its timeout: 46% of decisions now need round 1
  against 1.5% before. Not a fault; the pace is set by mining, as intended.
