# Bank drill on testnet 4 (2026-12-16/17)

The drill of [2026-12-15](bank-drill-2026-12-15.md) again, from genesis, with its five fixes and the
founding rule in the chain. Network `pcnext-testnet-4`, build 0787749, starting parameters unchanged.
Coins came from val1's testnet miner; the Bitcoin and Tron transactions are made up.

| Step | Result |
|---|---|
| Founding with 1,000 P, capital paid in first | passed, twice (banks A and B; heights 3,309 and 6,127) |
| Waiting 1,000 blocks, then open | passed |
| Deposit of 40 P | passed; about 4 P to the reserve |
| Withdrawal of 35 P settled in one transaction (fix 5) | passed |
| Release below the reserve rule | refused at inclusion with its reason; the key's next transaction passed (fix 1) |
| FX: customer buys 12 P, bank fills | passed; settled after the dispute window, first valuation price 0.5 P per USDT |
| FX: bank refunds before filling | passed |
| FX: customer disputes a fill, bank refunds | passed; locked until the refund |
| FX: nobody fills | passed; the primes went back at the deadline |
| FX: customer sells, bank pays 5 P | passed |
| Interbank loan, 20 P for 3,000 blocks | passed; rate 7.00% from one sample (fix 3) |
| Fed loan of 10 P against that note, repaid | passed; 10.073972 P owed, as computed by hand |
| Fed loan not repaid, pledged note still open | passed: in the first block after the deadline the note passed to the Fed and the loan closed; the note's 20.001 P was then paid to the Fed |
| Fed loan not repaid, pledged note already paid off | passed: the bank was frozen and a deposit refused with its reason; it opened again once it repaid |

## Findings

1. **A reserve release carries at most about 3.2 P.** The reserve gets 10% of each coin deposited, so it
   holds pieces of about 0.05 P, and a release lists at most 64 of them. Nothing is stuck (a bank can
   release several times), but taking 100 P out needs over 30 transactions. **Decided 2026-12-17:** no
   change to the chain, because the bank should choose which primes it takes (some have earned more ring
   income than others). The wallet splits a large release into several; tried live the same day (3.9 P
   in two releases).
2. **Repaying the Fed early saves nothing.** A loan owes the interest of the whole term (345,600 blocks)
   from the start; this one was repaid after a few blocks and cost the full 0.073972 P. This is as
   designed; whether the interest should follow the time used is open.

3. **After a default the Fed keeps the whole note.** Bank A owed 10.000475 P and lost a note worth
   20.001 P; the difference stayed in the Fed fund. The design says the notes pass to the fund and does
   not mention a surplus (in a ring auction the surplus goes back to the borrower). Open: should the
   Fed return what it collects above the loan?
4. **A defaulting bank is not made to pay.** Bank A held far more than the 5 P it owed, and the chain only
   froze it. An unpaid withdrawal, by contrast, is taken from the reserve and the operations addresses.
   Open: should an overdue Fed loan be taken from the operations addresses too?

**How the default was run.** Validators val2 and val3 voted parameter 68 (the longest Fed loan) from
345,600 to 1,000 blocks, in force from height 9,307, and back from 10,639; a 1 P loan afterwards had the full
term again. The reference miners ran at 1 s instead of 4 s meanwhile (about 84 blocks a minute instead
of about 20), then went back.

## New rules for Fed loans (approved and built 2026-12-17; live at the next testnet reset)

The founder agreed on 2026-12-17: the Fed returns what it collects above the debt, a bank that can pay
is made to pay before its notes are taken, and interest runs only for the time used. Exact rules:

1. **Interest for the blocks used.** A loan's rate is fixed at borrowing, as now. What is owed at block h is
   the amount plus interest for the blocks since the loan was made, and for at least a new parameter,
   11,520 blocks (a day at 7.5 s), or the loan's term if that is shorter. `fed-repay` pays what is owed in
   the block that includes it; the wallet shows it beforehand. The limit per bank (parameter 69) still
   counts each loan with its full-term interest.
2. **At the deadline the chain collects.** In the first block after it, the chain takes what is owed from
   the bank's operations addresses, in role order. If that covers it, the loan closes, the pledged notes
   are free again and the bank is not frozen. The reserve account is never used: it protects customers.
   Unpaid withdrawals due in the same block are paid first.
3. **If that is not enough,** the bank is frozen, the rest stays owed at the same rate, and the pledged
   notes pass to the Fed. The chain tries the operations addresses again every 100 blocks.
4. **Only money received counts.** Today a note counts against the loan at once, for all it still owes,
   even if its issuer never pays. Instead each payment on it lowers the loan when it arrives.
5. **The rest goes back.** When the loan is paid in full, whoever paid, the notes still open return to
   the bank, the part of a payment above the debt goes to its first operations address, and the bank
   unfreezes if nothing else is overdue.

Example, the drill's loan 1: Bank A owed 10.000475 P and held far more. Under these rules the chain takes
the 10.000475 P, and A keeps its 20.001 P note. Had A been empty, the note would have passed to the Fed,
and of B's 20.001 P the Fed would have kept what was owed and A received about 10 P.

These change the block rules and the state: next testnet reset.

As built: the notes the Fed takes are held by a keyless account of that loan, so a payment counts however it
arrives (from the issuer, an account-lien sweep or ring income), and what is left there at the end is the bank's. The
minimum interest is parameter 77. Open: a note held by a keyless account cannot claim a ring pledged for it.

## The ring auction (same day)

Grace and auction shortened to 1,200 blocks each in the genesis file. A borrower pledged ring 1 and
never paid; the lender claimed at 1,415; bids of 0.25 (the debt), 0.3, 0.35 and 0.5 P; closed at 2,616.
The highest bidder got the ring, the lender its 0.25 P, the borrower the other 0.25 P, and the losing
bids went back. Not covered: ring income during an auction, an auction with no outside bid.
