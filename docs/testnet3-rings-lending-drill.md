# Testnet 3 drill: rings and lending (2026-12-12/13)

The first rings and the first ring mortgages on a live network (`pcnext-testnet-3`, validators
val1, val2, val3). The goal was to open rings, let people borrow against them and repay, and see
how it goes before banks are built. Script: `scripts/drill/rings-lending-drill.sh`. Mortgage rules
as built: "Ring mortgages, part 1" in `monetary-layer.md`.

## Summary

- **Rings and mortgages work end to end.** 13 rings opened. Four secured loans covered the four
  cases: on time, late and caught up, default with foreclosure, and early repayment. Every one
  ended as the rules say.
- **One serious bug, found on the first ring:** a false "damaged" alarm in the state store's
  background check stopped all three validators (fixed in 484f1e9). The chain was down almost
  9 hours, until the fix was approved and rolled out.
- **Memory levels off.** Validator memory rose from about 50 MB to about 185 MB while ring mining
  caught up, then stayed flat for the last two hours. No leak was found.
- **Speed:** about 20 blocks a minute (about 3 s per block) with ring mining, notes and loans
  together, against about 30 before. No safety faults on any validator.
- **The rings caught up with the main chain.** All 13 were mined to q ≈ 380,000, the frontier,
  and then advanced at the main chain's pace.

## Set-up

- Validators at build 484f1e9 (the fix) after the restart; the reference miners at 759836e from
  2026-12-13 (the resubmit fix).
- A follower on val2 (index and query socket) answered the clients' ring queries (type 67).
- Eleven drill keys: fund, founder1–3, ringminer, lender1–2, borrower1–4. One ring miner
  (`ring-mine`) ran for about 5 hours.

## Timeline (UTC)

| When | What |
|---|---|
| 12-12 20:24, h 25,709 | First rings open. All 3 validators and the follower stop: "phase 4: open pools: an entry without a pool" |
| 12-12 20:24 → 12-13 05:08 | Chain down. Cause found offline; fix built and tested; restart approved |
| 12-13, early | Fixed validators swapped in one at a time; val3's own block files were bad and it re-synced from val2 in about 3 minutes |
| 05:08 | Blocks resume (a drill miner was started: the reference miners did not resubmit their work) |
| 05:13 | Ring miner starts; 13 rings open in total |
| ~05:15–05:35 | Loans issued, paid, claimed and foreclosed (play ended at h 26,245) |
| 06:02–06:33 | The daily system updates restart validators and miners on each host, one host at a time |
| by 09:30 | Rings caught up with the frontier |
| 10:33 | Ring miner ends. Height 32,592 at 10:44 |

## Rings

| Ring | D | Opened by | Note |
|---|---|---|---|
| 1 | −11 | founder1 | |
| 2 | 5 | founder1 | |
| 3 | 8 | founder1 | |
| 4 | −4 | borrower2 | pledged (late loan, caught up) |
| 5 | −3 | borrower1 | pledged (on-time loan) |
| 6 | −8 | borrower4 | pledged (early repayment) |
| 7 | −43 | founder3 | |
| 8 | −19 | founder2 | |
| 9 | −7 | borrower3 | pledged, **foreclosed**: payee is now lender2 |
| 10 | 12 | founder2 | |
| 11 | 17 | founder3 | |
| 12 | 13 | founder2 | |
| 13 | −67 | founder3 | |

Eight of the nine imaginary quadratic PIDs are now open. Only D = −163 is left, and after it no
imaginary ring can ever open (PID-only rule). Every ring was mined to about q = 380,800. After the
restart, the ring miner had 9,112 works accepted and 9 refused, all 9 as "already recorded" (repeats
after its restart). Nothing was refused as invalid.

## Loans

Each loan: 1 P, three payments of 0.4 P every 150 blocks, grace 100 blocks, secured by the
borrower's ring (note version 2 with a lien).

| Borrower | Ring | Case | Result |
|---|---|---|---|
| borrower1 | 5 | pays on time | paid in full; the lien ended |
| borrower2 | 4 | late, then catches up | lender1 claimed the income at h 26,020 (the payee became lender1); borrower2 paid at h 26,058; the payee returned to borrower2 |
| borrower3 | 9 | defaults | lender2 claimed the income, then foreclosed at h 26,087 (past due + grace); the lien and note were erased; lender2 is ring 9's payee for good |
| borrower4 | 6 | repays early | paid 1.2 P at once; the lien ended |

Play ended at h 26,245 with all four notes closed and no ring pledged. A pledged ring's payee
could not be changed (the check works at form and at apply). Load: 100 small unsecured notes
between the founders, all open at the end.

## Memory

val1 (`rss_anon`, the validator's own memory), sampled every 5 minutes:

| Time | Height | val1 |
|---|---|---|
| 05:18 | — | 48 MB |
| 05:56 | 26,699 | 121 MB |
| 06:17 | 27,126 | 98 MB (restarted 06:11 by the system updates) |
| 07:18 | 28,440 | 169 MB |
| 07:59 | 29,310 | 136 MB (freed without a restart) |
| 08:41 | 30,189 | 186 MB |
| 09:01–10:44 | 30,631–32,592 | 186–188 MB (flat) |

val2 and val3 ended at 185 MB and 189 MB. The highest value seen anywhere was 189 MB, against a
600 MB safety stop that never fired and a 1.2 GB service limit. The early climb (about 85 KB per
block) first looked like a leak. Over the full run it is a working set that fills while ring work
is heavy, is reused, and levels off once the rings have caught up. The follower stayed at about
57–72 MB.

## Problems found and fixed

1. **False damage alarm halted the chain (fixed, 484f1e9).** The state store's background check
   of open pools read a record through a reader built over a temporary that had already been
   freed. With the first ring pools it saw garbage, reported damage and stopped every node, as
   designed for real damage. The full `verify` on a copy of val1's data passed with both the old
   and the new binary. Fix: keep the record alive while it is read. A search found no other
   reader over a temporary.
2. **Miners did not resubmit (fixed, 759836e).** After the restart no blocks came, because the
   reference miners waited for a decision on work they had already sent. Now a miner resubmits
   if nothing is decided for 60 s. Deployed on all three reference miners on 2026-12-13.
3. **Wallet could not pay a note price from several coins (fixed, 759836e).** The planner allowed
   only one output; a price spanning several holdings failed.
4. **Lost transfers.** Funding transfers sent just before the halt were never included. The
   wallet kept them pending; they were forgotten (`wallet pending --forget`) and sent again.
5. **A lender with two loans at once reused the same coins (fixed after the drill, client).** The
   second loan was refused at inclusion, and the retries then left a nonce gap. The wallet now holds
   the coins of every transaction still waiting (`spend` lines in `sent.log`); `note-cosign` refuses
   a price that needs held coins and names the transaction the borrower should forget, which frees
   its nonce. Tested in `next_net_index` (two loans at once).
6. **System updates restart our services (fixed 2026-12-13).** The daily unattended updates
   restarted the validator and miners on each host (06:02–06:33). The updates no longer restart
   any `pcnext-` service (`/etc/needrestart/conf.d/pcnext-no-restart.conf` on each host).
7. **One validator's block files were bad after the halt.** val3's files ended in a bad block
   25,704, so rebuilding its state did not help. Moving its `chain` directory aside and catching
   up from a peer took about 3 minutes for 25,000 blocks (kept as `chain.broken-20261213`).

8. **A claim on a ring the note held no lien on waited for ever (fixed after the drill).** Found in
   the unsecured-default test (below). Validators checked a note transaction's form when it arrived
   and its state only at inclusion, so an impossible claim was "accepted", then left out of every
   block while holding the holder's next nonce and a mempool slot. Now validators check the note
   state when a note transaction arrives (`Engine::checkNoteState`, shared with inclusion) and refuse
   it with the reason; after each block they drop waiting note transactions the new state refuses.
   A note whose issue or endorsement is still waiting is judged at inclusion only, as before. The
   wallet's `note-claim --query` first checks that the holder holds the note, that something is
   overdue, and that the ring is pledged to it.

9. **The follower's index stopped at the first claim (fixed after the drill).** Found while
   retesting problem 8: the index on val2 had been stopped since height 26,020 (05:24), where
   lender2 first took borrower3's ring income. The ring batch at height h comes before main block h
   and reported its rows' 15% founder share to the payee of the moment; a payee change in block h
   (a claim, a catch-up giving the income back, or `RING_PAYEE`) counts for those rows too, so the
   ledger paid the new payee while the reported events still named the old one, and the index's
   per-block check (events against ledger) stopped it. The chain's balances were right throughout;
   lookups by transaction hash, address histories and `wallet pending` on the follower were not.
   Fix: `Engine::reportPayeeMove` reports the move of those founder shares before each payee
   change; test `next_ring_mine_payee` (fails without the fix). The index on val2 was rebuilt with
   `reindex` (20 minutes to height 48,642, 1.78 million events) and runs again. Lesson: the drill
   checked the note and ring queries, which read the chain state, but not the follower's index
   status, which said `STOPPED` the whole time.

## An unsecured default (tested 2026-12-13, 12:30–12:35 UTC)

founder1 issued lender1 a note for 0.3 P, to be repaid in two payments of 0.2 P (the first due at 34,725),
with no ring pledged. lender1 endorsed it to lender2 with recourse.

| Height | What the chain showed |
|---|---|
| 34,686 | note open, 0.4 P owed |
| 34,690 | holder lender2; lender1 listed as endorser with recourse |
| 34,729 | OVERDUE 0.2 P, in founder1's public list of notes |
| 34,768 | OVERDUE 0.4 P; founder1 paid 0.4 P late; the note closed and lender2 was paid |

- An unsecured default has no remedy on chain: the note stays open and overdue, visible to all (the
  credit record), with no expiry or write-off. Recourse is listed, not enforced. No interest accrues
  on the arrears. The issuer can cure it at any time by paying; the payment goes to the holder then.
- lender2's claim on founder1's unpledged ring 1 was accepted when sent and dropped at inclusion
  (problem 8); ring 1 still paid founder1. The stuck transaction was forgotten in lender2's wallet.
- Proposed answer, not built: account liens (`monetary-layer.md`, "Account liens", 2026-12-13).

## Lessons

- A check that stops the node on damage is only as good as the check. A bug in it stopped every
  node at once, since they all ran the same code on the same data. Before stopping, the node
  could re-check by a different route (re-read, or recompute the root).
- Roll-outs must stop at the first host that fails to come up. The restart script went on to the
  next host while val3 was down.
- Miners must not depend on validators remembering their work across a restart.
- Fault model, tested after the drill: the quorum is 2 of 3 (⌈2n/3⌉). On 2026-12-13 val3's
  validator was stopped for 5.5 minutes (11:00:52–11:06:18 UTC, heights 32,940–33,058). val1 and
  val2 kept deciding at about 24 blocks a minute with no safety faults, and val3 was back at the
  tip within 30 seconds of starting. One validator down does not stop the chain.

## Not built yet (from the mortgage design)

Built after the drill (2026-12-13, version 3 pledges): the auction at a claim, income taken by
the lender counting toward the arrears, the 30-day minimum grace (`monetary-layer.md`, "Ring
mortgages, part 2"). Still open: repay-and-sell in one transaction; owner versus payee
(leasing); bank capital checks on secured notes. Deferred to the next testnet: the Fed tax on
ring issuance and the ring share moving to the Fed fund.
