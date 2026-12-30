#!/usr/bin/env python3
"""Publishes the explorer dashboard's data (docs/explorer-dashboard.md, docs/governance-page.md) as
chain.json, economy.json, rings.json and governance.json on primechainlabs.com (read only).

Run every 2 minutes (systemd timer) on a host with a synced follower. It asks the follower
(`primechain-next-explorer latest|miners|supply --json`, `primechain-next-wallet banks|rings --json`),
keeps its own history of samples (every run for 48 hours, then one an hour for 30 days, one testnet
only: a new network starts it again), and uploads three small files. No keys are involved except the
upload key; nothing is signed or sent to the chain.
"""
import datetime
import json
import os
import subprocess
import sys
import tempfile
import time

BIN = os.environ.get("PC_BIN", "/opt/pcnext/drill")
NETWORK = os.environ.get("PC_NETWORK", "pcnext-testnet-9")
QUERY = os.environ.get("PC_QUERY", "/var/lib/pcnext/follower/query.sock")
RUN_AS = os.environ.get("PC_RUN_AS", "pcnext")  # empty: run the tools as this user
STATE = os.environ.get("PC_STATE", "/var/lib/pcnext-publish/dashboard.history")
KEY = os.environ.get("PC_UPLOAD_KEY", "/root/.ssh/primechain_midlincoln_records_rsa")
DEST = os.environ.get("PC_UPLOAD_DEST", "midlincoln@162.144.144.127:public_html/primechainlabs.com/")
VALIDATORS = os.environ.get("PC_VALIDATORS", "192.81.209.230:9339,137.184.129.231:9339,134.209.215.17:9339").split(",")
DRY = os.environ.get("PC_DRY_RUN", "")  # a directory: write the files there and upload nothing

FULL_SECONDS = 48 * 3600   # every sample for this long
KEEP_SECONDS = 30 * 86400  # then one an hour, for this long
MICRO = 1_000_000


def run(args, timeout=120):
    out = subprocess.run((["sudo", "-u", RUN_AS] if RUN_AS else []) + args, capture_output=True, text=True, timeout=timeout)
    if out.returncode != 0:
        raise RuntimeError(f"{os.path.basename(args[0])}: {out.stderr.strip()}")
    return out.stdout


def follower(tool, *args, lines=False):
    text = run([f"{BIN}/{tool}", *args, "--network", NETWORK, "--query", QUERY, "--json"])
    if lines:
        return [json.loads(l) for l in text.splitlines() if l.strip()]
    return json.loads(text)


def node(endpoint):
    """A validator's public port: answering, height, build (primechain-next-miner status)."""
    try:
        text = run([f"{BIN}/primechain-next-miner", "status", "--network", NETWORK, "--connect", endpoint], timeout=20)
    except (RuntimeError, subprocess.TimeoutExpired):
        return {"endpoint": endpoint.split(":")[0], "answering": False}
    fields = dict(line.split(": ", 1) for line in text.splitlines() if ": " in line)
    return {"endpoint": endpoint.split(":")[0], "answering": True, "height": int(fields.get("height", 0)), "build": fields.get("build", "")}


def micro(text):
    """An amount from the tools -> micro-units, exact. The explorer's JSON gives micro-units ("12345678"),
    the wallet's gives P with six decimals ("12.345678")."""
    text = str(text)
    if "." not in text:
        return int(text)
    whole, _, frac = text.partition(".")
    return int(whole) * MICRO + int((frac + "000000")[:6])


def p(units):
    """micro-units -> a number of P for the pages (6 decimals, as a float is enough for display)."""
    return round(units / MICRO, 6)


def history(now, network, sample):
    """Appends this run's sample; returns the kept samples, oldest first."""
    kept = []
    try:
        with open(STATE) as f:
            for line in f:
                s = json.loads(line)
                if s.get("network") == network and now - s["t"] < KEEP_SECONDS:
                    kept.append(s)
    except (OSError, ValueError):
        pass
    kept.append(dict(sample, t=now, network=network))
    thinned, last_hour = [], None
    for s in kept:  # older than 48 hours: the first sample of each hour
        if now - s["t"] < FULL_SECONDS:
            thinned.append(s)
        elif int(s["t"] // 3600) != last_hour:
            thinned.append(s)
            last_hour = int(s["t"] // 3600)
    os.makedirs(os.path.dirname(STATE), exist_ok=True)
    with open(STATE + ".tmp", "w") as f:
        f.writelines(json.dumps(s, separators=(",", ":")) + "\n" for s in thinned)
    os.replace(STATE + ".tmp", STATE)
    return thinned


# Where credited primes came from, for the economics page: (kind, cause) -> a label. Only block rewards
# and the Fed tax are new primes; the rest moves primes that exist already.
LABELS = {
    ("range-reward", ""): "block rewards (ranges)",
    ("prime-reward", ""): "block rewards (closing primes)",
    ("fed-tax", ""): "Fed tax into the Fed fund",
    ("distribution", ""): "fee pool paid to validators",
    ("received", "validator-pay"): "validator pay from the Fed fund",
    ("received", "puzzle-prize"): "puzzle prizes",
    ("received", "cash-stamp"): "cash stamps",
    ("received", ""): "transfers received",
}


def main() -> int:
    now = time.time()
    updated = datetime.datetime.fromtimestamp(now, datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    status = follower("primechain-next-explorer", "status")
    network, height = status["network"], int(status["height"])
    latest = follower("primechain-next-explorer", "latest", "25", lines=True)
    supply = follower("primechain-next-explorer", "supply")
    banks = follower("primechain-next-wallet", "banks")
    m = supply["main"]
    sample = {
        "height": height,
        "frontier": str(status["chain_frontier"]),
        "issued": micro(supply["issued"]),  # main chain and rings: one unit of account (rings design R11)
        "block_rewards": micro(m["block_rewards"]),
        "fed_tax": micro(m["fed_tax"]),
        "fed_fund": micro(m["fed_fund"]) + micro(supply["fed_fund_rings"]),
        "cash": micro(m["cash_outstanding"]),
        "rings_issued": micro(supply["rings_issued"]),
    }
    hist = history(now, network, sample)

    top = {}
    for b in follower("primechain-next-explorer", "latest", "1000", lines=True):
        t = top.setdefault(b["provider"], {"primes": 0, "ranges": 0})
        t["primes"] += 1
    chain = {
        "network": network, "height": height, "updated": updated, "build": status["build"],
        "frontier": str(status["chain_frontier"]), "last_block_time": status["time"],
        "validators_active": status["validators_active"],
        "blocks": [{"height": b["height"], "time": b["local_time"], "prime": b["prime"], "gap": b.get("span"),
                    "by": b["provider"], "ranges": b["ranges"], "transfers": b["transfers"]} for b in latest],
        "closers": sorted(({"address": a, **v} for a, v in top.items()), key=lambda x: -x["primes"])[:10],
        "history": [[round(s["t"]), s["height"], s["frontier"]] for s in hist],
    }
    flows = {}
    for l in supply["lines"]:
        if l["ring"] != 0:
            continue
        # Every credit is shown: a cause without a label here goes under its own name.
        label = LABELS.get((l["kind"], l["cause"])) or (l["cause"] or l["kind"]).replace("-", " ")
        f = flows.setdefault(label, {"total": 0, "count": 0})
        f["total"] += micro(l["total"])
        f["count"] += l["count"]
    economy = {
        "network": network, "height": height, "updated": updated,
        "issued": p(sample["issued"]), "block_rewards": p(sample["block_rewards"]), "fed_tax": p(sample["fed_tax"]),
        "rings_issued": p(sample["rings_issued"]),
        "fed_fund": p(sample["fed_fund"]), "fed_fund_main": p(micro(m["fed_fund"])), "fed_fund_rings": p(micro(supply["fed_fund_rings"])), "fee_pool": p(micro(m["fee_pool"])), "cash_outstanding": p(sample["cash"]),
        "flows": [{"what": k, "total": p(v["total"]), "count": v["count"]} for k, v in flows.items()],
        "cash": [{"series": c["series"], "denomination": c["denomination"], "stamp": c["stamp"],
                  "outstanding": p(micro(c["outstanding"])), "spent": c["spent"], "frozen": c["frozen"], "closed": c["closed"]}
                 for c in supply["cash"]],
        "banks": [{"id": b["id"], "name": b["name"], "active": b["active"], "frozen": b["frozen"],
                   "capital": p(micro(b["capital"])), "deposits": p(micro(b["deposits"])), "customers": b["customers"],
                   "fed_shares": p(micro(b["fed_shares"])), "rate_bp": b["rate_bp"], "reserve_short": b["reserve_short"]}
                  for b in banks["banks"]],
        "redemptions_waiting": len(banks.get("redemptions", [])),
        "loans": len(banks.get("loans", [])),
        "discount_rate_bp": banks.get("discount_rate_bp"),
        "interbank_rate_bp": banks.get("interbank_rate_bp") if banks.get("interbank_samples") else None,
        # [time, issued, block rewards, Fed tax, Fed fund, cash, rings issued]
        "history": [[round(s["t"]), p(s["issued"]), p(s["block_rewards"]), p(s["fed_tax"]), p(s["fed_fund"]), p(s["cash"]),
                     p(s["rings_issued"])] for s in hist],
    }
    rings = {
        "network": network, "height": height, "updated": updated,
        "rings": [{"number": r["number"], "degree": r["degree"], "d": r["d"], "frontier": r["frontier"],
                   "issued": p(micro(r["issued"])), "fed_held": p(micro(r["fed_held"])), "rows": r["rows"]} for r in supply["rings"]],
    }

    g = follower("primechain-next-explorer", "governance")
    governance = {
        "network": network, "height": height, "updated": updated,
        "quorum": g["quorum"], "validators": g["validators_list"], "nodes": [node(e) for e in VALIDATORS],
        "params": g["params"], "proposals": g["proposals"], "votes_truncated": g["votes_truncated"],
    }

    files = {"chain.json": chain, "economy.json": economy, "rings.json": rings, "governance.json": governance}
    outdir = DRY or tempfile.mkdtemp()
    paths = []
    for name, data in files.items():
        path = os.path.join(outdir, name)
        with open(path, "w") as f:
            json.dump(data, f, separators=(",", ":"))
        os.chmod(path, 0o644)
        paths.append(path)
    if DRY:
        print(f"written to {outdir}: height {height}, " + ", ".join(f"{n} {os.path.getsize(os.path.join(outdir, n))} B" for n in files))
        return 0
    try:
        up = subprocess.run(["scp", "-q", "-o", "BatchMode=yes", "-o", "HostKeyAlgorithms=+ssh-rsa",
                             "-o", "PubkeyAcceptedAlgorithms=+ssh-rsa", "-i", KEY, *paths, DEST],
                            capture_output=True, text=True, timeout=120)
    finally:
        for path in paths:
            os.unlink(path)
        os.rmdir(outdir)
    if up.returncode != 0:
        print("upload:", up.stderr.strip(), file=sys.stderr)
        return 1
    print(f"uploaded: height {height}")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (RuntimeError, subprocess.TimeoutExpired, KeyError, ValueError) as e:
        print(e, file=sys.stderr)
        sys.exit(1)
