#!/usr/bin/env bash
# ring-find against the v2 vectors: every FIELD line must come out byte-identical, every NOCERT
# field must be reported as NOCERT (needs PARI/GP). Usage: ring_find_check.sh [WALLET]
set -u
W=${1:-build/primechain-next-wallet}
V=$(dirname "$0")/quadratic_vectors_v2.txt
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
ok=0 nocert=0 bad=0
while read -r tag dd rest; do
  D=${dd#D=}
  case "$tag" in
    FIELD)
      if HOME=$T "$W" ring-find --d "$D" --frontier 50 --out "$T/o" >/dev/null 2>&1 && [ "$(cat "$T/o")" = "$tag $dd $rest" ]; then
        ok=$((ok + 1))
      else bad=$((bad + 1)); echo "mismatch: D=$D"; fi ;;
    NOCERT)
      if HOME=$T "$W" ring-find --d "$D" --frontier 50 --out "$T/o" 2>&1 | grep -q NOCERT; then nocert=$((nocert + 1))
      else bad=$((bad + 1)); echo "NOCERT mismatch: D=$D"; fi ;;
  esac
done < "$V"
echo "FIELD identical: $ok, NOCERT agreed: $nocert, mismatches: $bad"
[ "$bad" -eq 0 ]
