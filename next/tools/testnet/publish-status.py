#!/usr/bin/env python3
"""Publishes the testnet's live state as status.json on primechainlabs.com (read only).

Run every few minutes (systemd timer) on a host with a synced follower. It asks the follower
(`primechain-next-explorer status --json`, `primechain-next-wallet banks --json`, `puzzles --json`)
and each validator's public port (`primechain-next-miner status`), keeps its own height samples
for blocks per hour and per day, and uploads one small file. No keys are involved except the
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
NETWORK = os.environ.get("PC_NETWORK", "pcnext-testnet-6")
QUERY = os.environ.get("PC_QUERY", "/var/lib/pcnext/follower/query.sock")
RUN_AS = os.environ.get("PC_RUN_AS", "pcnext")
VALIDATORS = os.environ.get("PC_VALIDATORS", "192.81.209.230:9339,137.184.129.231:9339,134.209.215.17:9339").split(",")
STATE = os.environ.get("PC_STATE", "/var/lib/pcnext-publish/status.heights")
KEY = os.environ.get("PC_UPLOAD_KEY", "/root/.ssh/primechain_midlincoln_records_rsa")
DEST = os.environ.get("PC_UPLOAD_DEST", "midlincoln@162.144.144.127:public_html/primechainlabs.com/status.json")


def run(args, timeout=60):
    out = subprocess.run(["sudo", "-u", RUN_AS] + args, capture_output=True, text=True, timeout=timeout)
    if out.returncode != 0:
        raise RuntimeError(f"{os.path.basename(args[0])}: {out.stderr.strip()}")
    return out.stdout


def follower(tool, *args):
    return json.loads(run([f"{BIN}/{tool}", *args, "--network", NETWORK, "--query", QUERY, "--json"]))


def validator(endpoint):
    try:
        text = run([f"{BIN}/primechain-next-miner", "status", "--network", NETWORK, "--connect", endpoint], timeout=20)
    except (RuntimeError, subprocess.TimeoutExpired):
        return {"answering": False}
    fields = dict(line.split(": ", 1) for line in text.splitlines() if ": " in line)
    return {"answering": True, "height": int(fields.get("height", 0)), "build": fields.get("build", "")}


def rates(now, height):
    """Blocks in the last hour and the last day, from samples this script keeps (26 hours of them)."""
    samples = []
    try:
        for line in open(STATE):
            t, h = line.split()
            if now - float(t) < 26 * 3600:
                samples.append((float(t), int(h)))
    except (OSError, ValueError):
        pass
    samples.append((now, height))
    os.makedirs(os.path.dirname(STATE), exist_ok=True)
    with open(STATE + ".tmp", "w") as f:
        f.writelines(f"{t} {h}\n" for t, h in samples)
    os.replace(STATE + ".tmp", STATE)

    def per(seconds, at_least):
        old = [(t, h) for t, h in samples if now - t >= at_least]
        if not old:
            return None
        t, h = min(old, key=lambda s: abs((now - s[0]) - seconds))
        return round((height - h) * seconds / (now - t))

    return per(3600, 3000), per(86400, 20 * 3600)


def main() -> int:
    now = time.time()
    s = follower("primechain-next-explorer", "status")
    banks = follower("primechain-next-wallet", "banks")["banks"]
    puzzles = follower("primechain-next-wallet", "puzzles")["puzzles"]
    hour, day = rates(now, int(s["height"]))
    data = {
        "network": s["network"],
        "height": s["height"],
        "build": s["build"],
        "frontier": s["chain_frontier"],
        "last_block_time": s["time"],
        "blocks_last_hour": hour,
        "blocks_last_day": day,
        "validators_active": s["validators_active"],
        "validators": [dict(endpoint=e.split(":")[0], **validator(e)) for e in VALIDATORS],
        "banks": sum(1 for b in banks if b.get("active") and not b.get("frozen")),
        "puzzles_open": sum(1 for p in puzzles if p.get("status") == "open"),
        "updated": datetime.datetime.fromtimestamp(now, datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    }
    with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False) as f:
        json.dump(data, f, separators=(",", ":"))
        path = f.name
    os.chmod(path, 0o644)
    try:
        up = subprocess.run(["scp", "-q", "-o", "BatchMode=yes", "-o", "HostKeyAlgorithms=+ssh-rsa",
                             "-o", "PubkeyAcceptedAlgorithms=+ssh-rsa", "-i", KEY, path, DEST],
                            capture_output=True, text=True, timeout=120)
    finally:
        os.unlink(path)
    if up.returncode != 0:
        print("upload:", up.stderr.strip(), file=sys.stderr)
        return 1
    print(f"uploaded: height {data['height']}")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (RuntimeError, subprocess.TimeoutExpired, KeyError, ValueError) as e:
        print(e, file=sys.stderr)
        sys.exit(1)
