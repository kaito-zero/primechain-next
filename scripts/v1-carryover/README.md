# v1 balance table (L1 carry-over)

`v1_balance_table.py` rebuilds every PrimeChain v1 balance from a v1 workdir, as the
carry-over list that `docs/next-plan.md` (L1) describes: address, prime, micro-units,
and one SHA3-256 hash over the whole list. Anyone with a v1 copy can run it and compare
the hash with a published one.

Python 3, standard library only.

## Run

```
# 1. bring a v1 workdir's indexes to its chain tip (v1 client)
primechain-client update-reward-index  WORKDIR
primechain-client update-address-index WORKDIR

# 2. build the table (up to a record height, or the indexes' end)
python3 v1_balance_table.py WORKDIR --height 43997 --out table/
```

`table/holdings.csv` is the canonical list (`address,prime,micro_units`, sorted by
address, then prime as a number, `\n` line ends). `summary.txt` gives its hash, the
number of holders, the supply and the largest holders. `totals.csv` sums each address.

## What it reads

| Index | Lines | Gives |
|---|---|---|
| `indexes/reward-index.dat` | `REWARD` | every credit: prime finder, composite providers, record providers (fees) |
| `indexes/address-index.dat` | `EVENT` | every address a transaction touches: sent, received, self, fee-paid |

v1 holdings are labelled by prime, so each credit and debit applies to (address, prime).

Two v1 state changes are in neither index and are rebuilt:

- **Validator pool credits.** Each prime's 1,000,000 micro-units, less what its record
  paid miners, go to `pcpool_validator_rewards_epoch_<n>`. All epoch pools are one line,
  `pcpool_validator_rewards`; their payouts are in the address index.
- **Reserve releases.** `pcreserve_validator_<address>` is counted with `<address>`:
  deposits to a reserve are transactions, its release back to the validator is not.

## Checks

On a v1 workdir synced to integer 32165 (height 32163):

- no negative holding;
- the supply is 3450.000000, exactly one prime unit for each of the 3,450 primes up to 32165;
- at an earlier height, a wallet's total and number of holdings equal what
  `primechain-client address-report` printed for it at that height.

A different copy of v1 at the same height must give the same hash. A different hash means
the copies differ (or the indexes do); `holdings.csv` can then be compared line by line.

## Limits

- It trusts the indexes the v1 client built from its record store; it does not re-verify
  records or certificates.
- The pool and reserve rules above follow v1 as launched (45% / 45% / 10%). If v1 changed
  its split or its reserve handling at some height, the table needs the same change.
