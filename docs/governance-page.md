# The governance page (agreed 2026-12-30)

A page on primechainlabs.com, `governance.html`, updated every 2 minutes like the explorer and
economics pages (`explorer-dashboard.md`). Read only; nothing on it is signed or sent to the chain.

## What it shows

1. **Key settings**: about 20 parameters in plain words, grouped (main chain, Fed, rings, banks, cash,
   curve work, votes), each with its value and the block it applies from.
2. **Votes**: open and scheduled proposals first, then every proposal voted on the testnet, newest
   first: what it does, its outcome (decided and in force from height H, scheduled, open with n of q
   votes, or not passed), and **which validators signed it**, by key id, with the block of each vote.
3. **Validators**: the active set (key id, payout address) and each node's public port (answering,
   height, build).
4. **All parameters**, folded away: id, name, raw value, since.

## Where the data comes from

- A local query on the follower, `GOVERNANCE_REQUEST` (type 75): every parameter's history from the
  engine's parameter table, every GOVERNANCE transaction the index has seen (by height and position,
  read back from the stored blocks; newest first when they pass 3 MB, with a flag), and the open and
  scheduled proposals (the same list as VALIDATORS).
- `primechain-next-explorer governance [--json]` groups the votes by proposal, names each change, and
  works out the outcome: open or scheduled while the engine lists it so; after that decided if it had a
  quorum of votes, otherwise not passed.
- The publisher writes `governance.json` with it and with each validator's status from its public port.

No validator change: the query is answered by the follower.

Decided with the founder: show who signed each vote (yes); the page is called "Governance".
