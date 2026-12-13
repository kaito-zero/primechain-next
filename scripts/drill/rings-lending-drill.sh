#!/usr/bin/env bash
# Testnet 3 drill: rings and lending (2026-12-12). Runs on a host with a follower (query.sock) and a
# validator's public port. Participants are keys in $DRILL/keys; the "fund" key must hold coins.
#
#   rings-lending-drill.sh fund      give each participant coins
#   rings-lending-drill.sh rings     open the drill's rings (in parallel, one opener per participant)
#   rings-lending-drill.sh loans     four secured loans, lender1 -> borrower1/2, lender2 -> borrower3/4
#   rings-lending-drill.sh play      payments: on time (1), late then caught up (2), default (3), early (4)
#   rings-lending-drill.sh notes N   N small unsecured notes between the founders (load)
#   rings-lending-drill.sh report    rings, notes, liens
set -u
NET=${NET:-pcnext-testnet-3}
CONNECT=${CONNECT:-127.0.0.1:9339}
DRILL=${DRILL:-/var/lib/pcnext/drill}
BIN=${BIN:-/opt/pcnext/drill}
QUERY=${QUERY:-/var/lib/pcnext/follower/query.sock}
VECTORS=${VECTORS:-$BIN/quadratic_vectors_v2.txt}
LOG=$DRILL/drill.log
export HOME=$DRILL

wal() { "$BIN/primechain-next-wallet" "$@"; }
addr() { awk -v n="$1" '$1 == n { print $2 }' "$DRILL/addresses.txt"; }
key() { echo "$DRILL/keys/$1.key"; }
height() { "$BIN/primechain-next-miner" status --network "$NET" --connect "$CONNECT" | awk '/^height:/ { print $2 }'; }
say() { echo "$(date -u +%FT%TZ) h=$(height) $*" | tee -a "$LOG"; }
wait_height() { while [ "$(height)" -lt "$1" ]; do sleep 2; done; }
# Retry while the mempool is full ("busy").
send() {
    local out
    for _ in $(seq 1 30); do
        out=$("$@" 2>&1)
        if ! grep -q "busy" <<<"$out"; then echo "$out"; return 0; fi
        sleep 3
    done
    echo "$out"
}
ring_of() {  # the ring number whose payee is ADDR, first one
    wal rings --query "$QUERY" --network "$NET" | awk -v a="$1" '/^ring /{n=$2} $1=="payee" && $2==a {print n; exit}'
}

case "${1:-}" in
fund)
    for p in founder1 founder2 founder3 ringminer lender1 lender2 borrower1 borrower2 borrower3 borrower4; do
        amount=3; case $p in lender*) amount=8 ;; esac
        say "fund $p $amount"
        send wal transfer --network "$NET" --connect "$CONNECT" --key "$(key fund)" --to "$(addr $p)" --amount $amount --yes | tail -1 | tee -a "$LOG"
    done ;;
rings)
    # 14 rings: each borrower opens one (it pledges it later), the founders open the rest.
    declare -A plan=([borrower1]="-3" [borrower2]="-4" [borrower3]="-7" [borrower4]="-8"
                     [founder1]="-11 5 8" [founder2]="-19 12 13" [founder3]="-43 17 -67")
    for p in "${!plan[@]}"; do
        (for d in ${plan[$p]}; do
            say "ring-open $p D=$d"
            wal ring-open --network "$NET" --connect "$CONNECT" --query "$QUERY" --key "$(key $p)" --d "$d" --vectors "$VECTORS" --yes \
                >>"$DRILL/ring-open-$p.log" 2>&1
            say "ring-open $p D=$d exit $?"
        done) &
    done
    wait ;;
loans)
    i=0
    for pair in lender1:borrower1 lender1:borrower2 lender2:borrower3 lender2:borrower4; do
        L=${pair%%:*}; B=${pair##*:}; i=$((i + 1))
        ring=$(ring_of "$(addr $B)")
        [ -n "$ring" ] || { say "no ring for $B"; continue; }
        # 1.0 lent; 3 payments of 0.4 every 150 blocks (5 min); grace 100 blocks.
        wal note-issue --network "$NET" --connect "$CONNECT" --key "$(key $B)" --to "$(addr $L)" \
            --pay +150:0.4,+300:0.4,+450:0.4 --price 1 --lien-ring "$ring" --lien-grace 100 \
            --out "$DRILL/loan-$B.note" --yes >"$DRILL/loan-$B.issue" 2>&1
        grep -oE "note ID will be [0-9a-f]+" "$DRILL/loan-$B.issue" | head -1 | awk '{print $5}' >"$DRILL/loan-$B.id"
        say "loan $L -> $B on ring $ring: note $(cat "$DRILL/loan-$B.id")"
        send wal note-cosign --network "$NET" --connect "$CONNECT" --key "$(key $L)" --file "$DRILL/loan-$B.note" --yes | tail -1 | tee -a "$LOG"
    done ;;
play)
    # The schedule is read from the chain: payment k falls due at the k-th height of the note.
    pay() { send wal note-pay --network "$NET" --connect "$CONNECT" --key "$(key $1)" --note "$(cat "$DRILL/loan-$1.id")" --amount "$2" --yes | tail -1 | tee -a "$LOG"; }
    claim() { send wal note-claim --network "$NET" --connect "$CONNECT" --key "$(key $1)" --note "$(cat "$DRILL/loan-$2.id")" --ring "$3" --yes | tail -1 | tee -a "$LOG"; }
    first() { wal notes --query "$QUERY" --network "$NET" --note "$(cat "$DRILL/loan-$1.id")" --json | grep -oE '"next_height":[0-9]+' | head -1 | cut -d: -f2; }
    r2=$(ring_of "$(addr borrower2)"); r3=$(ring_of "$(addr borrower3)")
    a1=$(first borrower1); a2=$(first borrower2); a3=$(first borrower3)
    say "play: first payments due at $a1 (b1) $a2 (b2) $a3 (b3), then every 150; ring of borrower2 $r2, borrower3 $r3"
    say "borrower4 repays everything early"; pay borrower4 1.2
    wait_height $((a1 - 40)); say "payment 1: borrower1 pays on time"; pay borrower1 0.4
    wait_height $((a2 + 2)); say "payment 1 overdue for borrower2: lender1 takes the income"; claim lender1 borrower2 "$r2"
    wait_height $((a3 + 2)); say "payment 1 overdue for borrower3: lender2 takes the income"; claim lender2 borrower3 "$r3"
    wait_height $((a2 + 40)); say "borrower2 catches up (late)"; pay borrower2 0.4
    wait_height $((a3 + 102)); say "borrower3 past the grace: lender2 forecloses ring $r3"; claim lender2 borrower3 "$r3"
    wait_height $((a1 + 110)); say "payment 2: borrower1 and borrower2 pay"; pay borrower1 0.4; pay borrower2 0.4
    wait_height $((a1 + 260)); say "payment 3: borrower1 and borrower2 pay off"; pay borrower1 0.4; pay borrower2 0.4
    say "play done" ;;
notes)
    n=${2:-100}; fs=(founder1 founder2 founder3)
    for k in $(seq 1 "$n"); do
        a=${fs[$((k % 3))]}; b=${fs[$(((k + 1) % 3))]}
        send wal note-issue --network "$NET" --connect "$CONNECT" --key "$(key $a)" --to "$(addr $b)" \
            --pay +$((600 + k % 50)):0.001 --yes | tail -1 >>"$LOG"
    done
    say "notes: $n sent" ;;
report)
    wal rings --query "$QUERY" --network "$NET"
    for p in borrower1 borrower2 borrower3 borrower4; do
        [ -f "$DRILL/loan-$p.id" ] && { echo "== loan of $p"; wal notes --query "$QUERY" --network "$NET" --note "$(cat "$DRILL/loan-$p.id")" 2>&1 | head -12; }
    done ;;
*) sed -n 2,12p "$0"; exit 64 ;;
esac
