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

Two v1 state changes are not in either index, and are rebuilt here:

  validator pool credits   each prime's 1,000,000 micro-units, less what the
                           miners got, go to pcpool_validator_rewards_epoch_<n>;
                           all epoch pools are kept as one line,
                           pcpool_validator_rewards (their payouts are in the
                           address index, as transactions from the pools)
  reserve releases         a validator's reserve account
                           pcreserve_validator_<address> is shown together with
                           <address>: deposits to it are transactions, but its
                           release back to the validator is not

The result is the list a v1 -> Next carry-over needs: address, prime, micro-units, with a
SHA3-256 hash over its canonical form, so two people with two copies of v1 can
compare one line.

Usage:
  python3 v1_balance_table.py WORKDIR [--height H] [--out DIR] [--address A ...]

  --height H   stop at record height H (inclusive); default: the indexes' end
  --out DIR    write holdings.csv, totals.csv and summary.txt there
  --address A  print these addresses' totals (repeatable)

Canonical holdings.csv: header "address,prime,micro_units", one line per
non-zero holding, sorted by address then prime (as a number), "\\n" line ends,
no trailing spaces. The hash is SHA3-256 of that file's bytes.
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
    RESERVE = "pcreserve_validator_"

    def owner(address):
        if address.startswith("pcpool_validator_rewards"):
            return POOL
        if address.startswith(RESERVE):
            return address[len(RESERVE):]
        return address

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
            holdings[(owner(d["provider"]), int(d["integer"]))] += amount
            credits[d["provider"]] += amount
            if d["kind"] in ("prime", "composite"):
                minted[int(d["integer"])] += amount
            if d["kind"] == "prime":
                closed.add(int(d["integer"]))
            counts["reward " + d["role"]] += 1

    # The validators' share of each prime (10% at launch, plus rounding): whatever its record did
    # not pay to miners. The genesis prime 2 is paid in full to the genesis address.
    for prime in closed:
        rest = 1_000_000 - minted[prime]
        if rest > 0:
            holdings[(POOL, prime)] += rest
            counts["pool credit"] += 1

    with open(os.path.join(idx, "address-index.dat"), encoding="utf-8") as f:
        for line in f:
            if not line.startswith("EVENT "):
                continue
            d = dict(KV.findall(line))
            if int(d["height"]) > end_height:
                continue
            if d.get("amount_denominator", "1") != "1":
                sys.exit(f"unexpected denominator: {line.strip()}")
            key = (owner(d["address"]), int(d["prime"]))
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

    negative = {k: v for k, v in holdings.items() if v < 0}
    lines = ["address,prime,micro_units"]
    totals = collections.defaultdict(int)
    for (address, prime), amount in sorted(holdings.items(), key=lambda kv: (kv[0][0], kv[0][1])):
        if amount > 0:
            lines.append(f"{address},{prime},{amount}")
            totals[address] += amount
    canonical = ("\n".join(lines) + "\n").encode("ascii")
    digest = hashlib.sha3_256(canonical).hexdigest()
    supply = sum(totals.values())

    summary = [
        f"workdir        {args.workdir}",
        f"height         {end_height} (integer {end_height + 2})",
        f"holders        {len(totals)}",
        f"holdings       {len(lines) - 1}",
        f"supply         {supply / 1e6:.6f} ({supply} micro-units)",
        f"sha3-256       {digest}  (holdings.csv)",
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
        with open(os.path.join(args.out, "totals.csv"), "w", encoding="ascii", newline="\n") as f:
            f.write("address,micro_units\n")
            for address, amount in sorted(totals.items()):
                f.write(f"{address},{amount}\n")
        with open(os.path.join(args.out, "summary.txt"), "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    return 1 if negative else 0


if __name__ == "__main__":
    sys.exit(main())
