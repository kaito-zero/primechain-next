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

# 2. list each validator reward pool, from epoch 0 to the current one (v1 client; without
#    EPOCH it prints the current one). Run it on a copy of the record store: loading it
#    can write recovery files beside it.
for e in 0 1 2 3; do primechain-client validator-reward-pool STORE $e > pool-$e.txt; done

# 3. build the tables (up to a record height, or the indexes' end)
python3 v1_balance_table.py WORKDIR --height 43997 --out table/ \
    --pool-holdings pool-0.txt --pool-holdings pool-1.txt --pool-holdings pool-2.txt --pool-holdings pool-3.txt
```

Two canonical lists are written (`address,prime,micro_units`, sorted by address, then
prime as a number, `\n` line ends), each with its own hash in `summary.txt`:

| File | Pools | Reserves | For |
|---|---|---|---|
| `holdings.csv` | one per epoch, as in v1 | own lines, `pcreserve_validator_<address>` | publishing, for anyone to check against v1 |
| `holdings-genesis.csv` | as `holdings.csv` | counted with their validator | the genesis table |

`--pools merged` puts all epoch pools on one line, `pcpool_validator_rewards`, and
`--reserves validator` counts reserves with their validator in `holdings.csv` too.
`summary.txt` also gives the number of holders, the supply and the largest holders;
`totals.csv` sums each address.

## What it reads

| Index | Lines | Gives |
|---|---|---|
| `indexes/reward-index.dat` | `REWARD` | every credit: prime finder, composite providers, record providers (fees) |
| `indexes/address-index.dat` | `EVENT` | every address a transaction touches: sent, received, self, fee-paid |

v1 holdings are labelled by prime, so each credit and debit applies to (address, prime).

Two v1 state changes need more than the index lines say:

- **Validator pool credits.** Each prime's 1,000,000 micro-units, less what its record
  paid miners, go to `pcpool_validator_rewards_epoch_<n>`, `n` the validator epoch in
  force at that record. A prime's epoch comes from the pool that paid it out (address
  index); for primes a pool never paid out, from v1's own pool listing
  (`--pool-holdings`), or from its neighbours when both are in one epoch. Without
  listings, the tool stops if any prime is left unplaced (or use `--pools merged`).
- **Reserve unlocks.** An unlock (transaction version 8) is signed by the validator,
  but v1 takes the coins from `pcreserve_validator_<address>`. The index lists it as
  sent by the validator, so the tool moves that debit (and its fee) to the reserve.

## Checks

On a v1 workdir synced to integer 32165 (height 32163):

- no negative holding, with pools per epoch and reserves on their own lines (the form
  in which a wrong pool or reserve rule would show);
- the supply is 3450.000000, exactly one prime unit for each of the 3,450 primes up to 32165;
- every holding left in the four epoch pools (381 holdings, 38.1 P) equals v1's own
  `validator-reward-pool` listing at that height;
- `--pools merged --reserves validator` gives the same hash as the first version of this tool;
- at an earlier height, a wallet's total and number of holdings equal what
  `primechain-client address-report` printed for it at that height.

A different copy of v1 at the same height must give the same hash. A different hash means
the copies differ (or the indexes do); `holdings.csv` can then be compared line by line.

## Limits

- It trusts the indexes the v1 client built from its record store; it does not re-verify
  records or certificates.
- The pool and reserve rules above follow v1 as launched (45% / 45% / 10%). If v1 changed
  its split or its reserve handling at some height, the table needs the same change.
- What happens to the balances left in the pools is not decided here: the tables list
  them under the pool addresses, as v1 holds them.
