# Live explorer and economics dashboard (part 1 of the next leg)

Status: design sketch for the founder's agreement (2026-12-29). Nothing built.

## Goal

Let anyone see the chain working and the money in it, with live numbers, on primechainlabs.com:
blocks and primes as they close, where every coin came from and where it sits, banks, cash and
rings. Visitors and investors should not need a terminal or our help to answer "is it running?" and
"what is the supply?".

## Constraints

- The site is static hosting (cPanel, no server code). The pages read JSON files that our follower on
  val2 publishes, as `status.json` and `puzzles.json` already are.
- Updated every 2 minutes (today every 5). Each file stays small (under 200 KB) so the pages load fast
  on a slow line.
- Charts drawn by the page itself as SVG, no chart library and nothing loaded from other sites, in the
  site's existing style.
- History belongs to one testnet: it starts again at each reset. The pages say which testnet, and keep
  one summary line per earlier testnet (blocks, days, faults).
- Read only. No addresses are hidden (the chain is public), but they are shown shortened, with the full
  form on hover.

## Pages

**Chain (explorer.html)**
- Now: height, last block, blocks in the last hour and day, validators answering, build.
- A pace chart: blocks per hour over the last 48 hours.
- The last 25 blocks: height, time, closing prime, the gap it closed, who closed it, ranges, transfers
  and other items in it.
- Top miners over the last 1,000 blocks: ranges, primes, rewards (from `explorer miners`).
- A frontier chart: the largest prime over time.

**Economics (economy.html)**
- Supply: total main-chain primes issued, split by where they went (block rewards to miners, the Fed
  tax into the Fed fund, validator pay out of the fund, puzzle prizes, ring rows), as a stacked chart
  over time and a table now.
- The Fed fund: balance, income per epoch, what it paid out and to whom (validator pay, prizes).
- Rates: the Fed's discount rate and the interbank rate (when there are samples).
- Banks: per bank its capital, deposits, reserve account, Fed shares and any Fed loan; redemptions
  waiting and their deadlines.
- Cash: notes outstanding per denomination and in all, against the limits (500 P in all, 100 P per
  kind), stamps made, notes redeemed.

**Rings (on rings.html, a live section)**
- Open rings: number, degree (quadratic or cubic), discriminant, founder, frontier reached, rows mined
  by splitting type, ring primes issued.
- A chart of rows by type for each ring (for D = 49: split, partial, ramified, inert).

Puzzles already have their live page; the explorer links to it.

## Data

Three new files beside `status.json`, written by the publisher on val2:

| File | Holds |
|---|---|
| `chain.json` | the last 25 blocks, top miners, and hourly history (blocks, frontier) |
| `economy.json` | supply by kind now and hourly, the Fed fund, rates, banks, cash |
| `rings.json` | open rings, rows by type, issued |

The publisher keeps the hourly history in its state file (as it keeps block heights for the pace
today), so a restart loses nothing.

## New code (none of it in the validator)

- `primechain-next-explorer supply --json`: totals by kind of every issuance, read from the follower's
  index and state (the index already records rewards by kind per address; this sums them), plus the
  Fed fund and fee pool balances.
- `explorer rings --json` and `explorer cash --json`: open rings with rows by type; cash outstanding by
  kind. (Banks already have `wallet banks --json`.)
- The publisher: three more files, the 2-minute timer, the history.
- The pages: explorer.html, economy.html, and the live section of rings.html.

Only the follower and the publisher on val2 change. No validator change, no block format change, no
reset. Each new command gets a test that compares its totals with the ledger's own sums.

## Open questions for the founder

1. Update every 2 minutes: fine, or faster?
2. Names: "Economics" or "Money" for the page; "P" for primes as everywhere else.
3. Show the top miners by address, or only counts? (The chain is public either way.)
4. A public read API later (look up any address or block, not just the recent window). Not in this
   part: it means a service on val2 open to the internet, with its own limits.
5. Anything investors ask for that is missing from the lists above.

## Order of work

1. The explorer commands, with tests.
2. The publisher, run beside the old one until its files look right.
3. The pages, shown to the founder on a hidden address before they are linked from the site.
4. Upload and push after the founder's OK.
