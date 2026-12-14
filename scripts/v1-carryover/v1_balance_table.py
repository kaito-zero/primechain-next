#!/usr/bin/env python3
"""v1_balance_table.py: rebuild PrimeChain v1 balances from a v1 workdir's indexes.

The v1 client keeps two indexes beside its record store (update-reward-index,
update-address-index):

  indexes/reward-index.dat   one REWARD line per credit: prime finder, composite
                             providers, record providers, for every address
  indexes/address-index.dat  one EVENT line per address a transaction touches:
                             sent, received, self, fee-paid

Holdings are labelled by prime (v1 wallets hold micro-units of individual
primes), so every credit and debit is applied to (address, prime).

Two v1 state changes need more than the index lines say:

  validator pool credits   each prime's 1,000,000 micro-units, less what the
                           miners got, go to pcpool_validator_rewards_epoch_<n>,
                           n the validator epoch in force at that record. The
                           epoch of a prime comes from the pool that paid it out
                           (address index), from v1's own pool listing
                           (--pool-holdings) for primes never paid out, or from
                           its neighbours when both sides are in one epoch.
  reserve unlocks          an unlock (transaction version 8) is signed by the
                           validator, but v1 takes the coins from its reserve,
                           pcreserve_validator_<address>; the index lists it as
                           sent by the validator, so the debit is moved to the
                           reserve here.

The result is the list a v1 -> Next carry-over needs: address, prime, micro-units, with a
SHA3-256 hash over its canonical form, so two people with two copies of v1 can
compare one line.

Usage:
  python3 v1_balance_table.py WORKDIR [--height H] [--out DIR] [--address A ...]
                              [--pools epoch|merged] [--reserves separate|validator]
                              [--pool-holdings FILE ...]

  --height H          stop at record height H (inclusive); default: the indexes' end
  --out DIR           write holdings.csv, holdings-genesis.csv, totals.csv and summary.txt
  --address A         print these addresses' totals (repeatable)
  --pools             epoch (default): one pool per validator epoch, as in v1;
                      merged: all epoch pools as one line, pcpool_validator_rewards
  --reserves          separate (default): pcreserve_validator_<address> as its own line;
                      validator: counted with <address>
  --pool-holdings F   the output of `primechain-client validator-reward-pool STORE EPOCH`,
                      one file per epoch (repeatable): places the primes a pool never paid
                      out, and is checked against the table

Two tables are written. holdings.csv is the detailed form chosen by --pools and
--reserves (by default as v1 keeps it, for anyone to check). holdings-genesis.csv
is the same with every reserve counted with its validator, for a genesis table.

Canonical form of both: header "address,prime,micro_units", one line per non-zero
holding, sorted by address then prime (as a number), "\\n" line ends, no trailing
spaces. Each hash is SHA3-256 of that file's bytes.
"""
import argparse
import collections
import hashlib
import os
import re
import sys

KV = re.compile(r"(\w+)=(\S+)")


def read_meta(path):
    meta = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            if "=" in line:
                k, v = line.strip().split("=", 1)
                meta[k] = v
    return meta


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("workdir")
    ap.add_argument("--height", type=int, default=None)
    ap.add_argument("--out", default=None)
    ap.add_argument("--address", action="append", default=[])
    ap.add_argument("--pools", choices=("epoch", "merged"), default="epoch")
    ap.add_argument("--reserves", choices=("separate", "validator"), default="separate")
    ap.add_argument("--pool-holdings", action="append", default=[])
    args = ap.parse_args()

    idx = os.path.join(args.workdir, "indexes")
    rmeta = read_meta(os.path.join(idx, "reward-index.meta"))
    ameta = read_meta(os.path.join(idx, "address-index.meta"))
    r_end, a_end = int(rmeta["checkpoint_integer"]), int(ameta["checkpoint_integer"])
    # v1 records: record height = integer - 2 (the genesis record holds the integer 2).
    end_height = min(r_end, a_end) - 2
    if args.height is not None:
        if args.height > end_height:
            sys.exit(f"--height {args.height} is past the indexes (reward to integer {r_end}, "
                     f"address to integer {a_end}); run update-reward-index and update-address-index first")
        end_height = args.height
    if r_end != a_end and args.height is None:
        print(f"note: the two indexes end at different integers (reward {r_end}, address {a_end}); "
              f"using height {end_height}", file=sys.stderr)

    POOL = "pcpool_validator_rewards"
    POOL_EPOCH = POOL + "_epoch_"
    RESERVE = "pcreserve_validator_"

    holdings = collections.defaultdict(int)     # (address, prime) -> micro-units
    minted = collections.defaultdict(int)       # prime -> micro-units paid to miners for it
    closed = set()                              # primes whose record paid a prime finder
    credits = collections.Counter()             # per address, for the summary
    counts = collections.Counter()

    with open(os.path.join(idx, "reward-index.dat"), encoding="utf-8") as f:
        for line in f:
            if not line.startswith("REWARD "):
                continue
            d = dict(KV.findall(line))
            if int(d["height"]) > end_height:
                continue
            amount = int(d["amount"])
            if amount == 0:
                continue
            # The credited asset is the prime named by the record's integer (rewards are
            # minted in the prime being certified; composite rewards in the next prime).
            holdings[(d["provider"], int(d["integer"]))] += amount
            credits[d["provider"]] += amount
            if d["kind"] in ("prime", "composite"):
                minted[int(d["integer"])] += amount
            if d["kind"] == "prime":
                closed.add(int(d["integer"]))
            counts["reward " + d["role"]] += 1

    # The epoch of each pool prime. A pool's payouts name it, at any height (a prime's epoch does
    # not change); v1's listing of a pool names the primes still in it.
    epoch_of = {}

    def place(prime, epoch, source):
        if epoch_of.get(prime, epoch) != epoch:
            sys.exit(f"prime {prime} is in pool epoch {epoch_of[prime]} and in pool epoch {epoch} ({source})")
        epoch_of[prime] = epoch

    events = []
    with open(os.path.join(idx, "address-index.dat"), encoding="utf-8") as f:
        for line in f:
            if not line.startswith("EVENT "):
                continue
            d = dict(KV.findall(line))
            if d["address"].startswith(POOL_EPOCH) and d["direction"] == "sent":
                place(int(d["prime"]), int(d["address"][len(POOL_EPOCH):]), "address index")
            if int(d["height"]) <= end_height:
                events.append((d, line))
    listed = {}  # (epoch, prime) -> micro-units, from v1's pool listings
    for path in args.pool_holdings:
        with open(path, encoding="utf-8") as f:
            for line in f:
                m = re.match(r"VALIDATOR_REWARD_HOLDING epoch=(\d+) prime=(\d+) micro_units=(\d+)", line)
                if m:
                    epoch, prime, amount = map(int, m.groups())
                    place(prime, epoch, path)
                    listed[(epoch, prime)] = amount

    # The validators' share of each prime (10% at launch, plus rounding): whatever its record did
    # not pay to miners. The genesis prime 2 is paid in full to the genesis address.
    shares = {}
    for prime in closed:
        rest = 1_000_000 - minted[prime]
        if rest > 0:
            shares[prime] = rest
    known = sorted(epoch_of.items())
    for a, b in zip(known, known[1:]):
        if b[1] < a[1]:
            sys.exit(f"pool epochs go back: prime {a[0]} in epoch {a[1]}, prime {b[0]} in epoch {b[1]}")
    unplaced = []
    if args.pools == "epoch":
        # Epochs are runs of consecutive records, so a prime between two primes of one epoch is in it.
        import bisect
        keys = [p for p, _ in known]
        for prime in shares:
            if prime in epoch_of:
                continue
            i = bisect.bisect_left(keys, prime)
            if 0 < i < len(keys) and known[i - 1][1] == known[i][1]:
                epoch_of[prime] = known[i][1]
            else:
                unplaced.append(prime)
        if unplaced:
            sys.exit(f"{len(unplaced)} primes' pool epochs are unknown (from {min(unplaced)} to {max(unplaced)}): "
                     "pass --pool-holdings with `primechain-client validator-reward-pool STORE EPOCH` for each "
                     "epoch, or use --pools merged")
    for prime, rest in shares.items():
        pool = POOL_EPOCH + str(epoch_of[prime]) if args.pools == "epoch" else POOL
        holdings[(pool, prime)] += rest
        counts["pool credit"] += 1

    for d, line in events:
        if d.get("amount_denominator", "1") != "1":
            sys.exit(f"unexpected denominator: {line.strip()}")
        address = d["address"]
        if d.get("version") == "8" and d["direction"] in ("sent", "fee-paid") and address == d.get("sender"):
            address = RESERVE + address  # reserve unlock: v1 debits the reserve, not the validator
            counts["reserve unlock " + d["direction"]] += 1
        if args.pools == "merged" and address.startswith(POOL_EPOCH):
            address = POOL
        key = (address, int(d["prime"]))
        amount = int(d["amount_micro_units"])
        direction = d["direction"]
        if direction == "sent":
            holdings[key] -= amount
        elif direction == "received":
            holdings[key] += amount
        elif direction == "fee-paid":
            holdings[key] -= amount
        elif direction == "self":
            pass  # outputs back to the sender; its fee is a separate fee-paid event
        else:
            sys.exit(f"unknown direction: {line.strip()}")
        counts["event " + direction] += 1

    # Checked before any folding: a reserve or a pool that goes below zero shows a wrong rule.
    negative = {k: v for k, v in holdings.items() if v < 0}
    mismatched = []
    if listed and args.pools == "epoch":
        at_end = {(int(a[len(POOL_EPOCH):]), p): v for (a, p), v in holdings.items() if a.startswith(POOL_EPOCH) and v}
        mismatched = sorted(k for k in set(at_end) | set(listed) if at_end.get(k, 0) != listed.get(k, 0))

    def table(fold_reserves):
        folded = collections.defaultdict(int)
        for (address, prime), amount in holdings.items():
            if fold_reserves and address.startswith(RESERVE):
                address = address[len(RESERVE):]
            folded[(address, prime)] += amount
        lines = ["address,prime,micro_units"]
        totals = collections.defaultdict(int)
        for (address, prime), amount in sorted(folded.items()):
            if amount > 0:
                lines.append(f"{address},{prime},{amount}")
                totals[address] += amount
        canonical = ("\n".join(lines) + "\n").encode("ascii")
        return canonical, hashlib.sha3_256(canonical).hexdigest(), totals, len(lines) - 1

    canonical, digest, totals, n_holdings = table(args.reserves == "validator")
    genesis, genesis_digest, _, _ = table(True)
    supply = sum(totals.values())

    summary = [
        f"workdir        {args.workdir}",
        f"height         {end_height} (integer {end_height + 2})",
        f"holders        {len(totals)}",
        f"form           pools {args.pools}, reserves {args.reserves}",
        f"holdings       {n_holdings}",
        f"supply         {supply / 1e6:.6f} ({supply} micro-units)",
        f"sha3-256       {digest}  (holdings.csv)",
        f"sha3-256       {genesis_digest}  (holdings-genesis.csv: reserves with their validator)",
        f"negative       {len(negative)}" + ("" if not negative else "  <-- the indexes do not balance; see below"),
        "",
        "events: " + ", ".join(f"{k}={v}" for k, v in sorted(counts.items())),
        "",
        "largest holders:",
    ]
    for address, amount in sorted(totals.items(), key=lambda kv: -kv[1])[:20]:
        summary.append(f"  {address}  {amount / 1e6:14.6f}  {100 * amount / supply:5.2f}%")
    for (address, prime), amount in sorted(negative.items())[:20]:
        summary.append(f"  NEGATIVE {address} prime {prime}: {amount}")
    if listed and args.pools == "epoch":
        summary.append("")
        summary.append(f"pool listings: {len(listed)} holdings in {len(args.pool_holdings)} file(s); "
                       f"{len(mismatched)} differ from the table" +
                       ("" if not mismatched else " (fine if the listing is from another height)"))
        for epoch, prime in mismatched[:10]:
            got = holdings.get((POOL_EPOCH + str(epoch), prime), 0)
            summary.append(f"  epoch {epoch} prime {prime}: table {got}, listing {listed.get((epoch, prime), 0)}")
    if args.address:
        summary.append("")
        summary.append("requested addresses:")
        for a in args.address:
            t = totals.get(a, 0)
            summary.append(f"  {a}  {t / 1e6:.6f}  ({100 * t / supply if supply else 0:.2f}%)  "
                           f"holdings={sum(1 for (x, _), v in holdings.items() if x == a and v > 0)}")
    text = "\n".join(summary) + "\n"
    print(text, end="")

    if args.out:
        os.makedirs(args.out, exist_ok=True)
        with open(os.path.join(args.out, "holdings.csv"), "wb") as f:
            f.write(canonical)
        with open(os.path.join(args.out, "holdings-genesis.csv"), "wb") as f:
            f.write(genesis)
        with open(os.path.join(args.out, "totals.csv"), "w", encoding="ascii", newline="\n") as f:
            f.write("address,micro_units\n")
            for address, amount in sorted(totals.items()):
                f.write(f"{address},{amount}\n")
        with open(os.path.join(args.out, "summary.txt"), "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    return 1 if negative else 0


if __name__ == "__main__":
    sys.exit(main())
