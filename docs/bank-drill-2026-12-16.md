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
   release several times), but taking 100 P out needs over 30 transactions. Proposal: the release names
   only the amount and the chain picks the coins, as for settlements (fix 5). Changes the block rules:
   next reset. Not yet agreed.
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

## The ring auction (same day)

Grace and auction shortened to 1,200 blocks each in the genesis file. A borrower pledged ring 1 and
never paid; the lender claimed at 1,415; bids of 0.25 (the debt), 0.3, 0.35 and 0.5 P; closed at 2,616.
The highest bidder got the ring, the lender its 0.25 P, the borrower the other 0.25 P, and the losing
bids went back. Not covered: ring income during an auction, an auction with no outside bid.
