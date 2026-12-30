#!/bin/sh
# The curve service's 2-minute step (docs/curve-service.md): new blocks from the follower into its own
# files, then curves.json up to primechainlabs.com. Read only: no keys, nothing sent to the chain.
set -e
QUERY=${PC_QUERY:-/var/lib/pcnext/follower/query.sock}
NETWORK=${PC_NETWORK:-pcnext-testnet-9}
DATA=${PC_CURVES_DATA:-/var/lib/pcnext-curves}
BIN=${PC_CURVES_BIN:-/opt/pcnext/drill/primechain-next-curves}
KEY=${PC_UPLOAD_KEY:-/root/.ssh/primechain_midlincoln_records_rsa}
DEST=${PC_UPLOAD_DEST:-midlincoln@162.144.144.127:public_html/primechainlabs.com/}
cd /tmp
runuser -u pcnext -- "$BIN" update --query "$QUERY" --network "$NETWORK" --data "$DATA" --max "${PC_CURVES_MAX:-3000}"
scp -q -o BatchMode=yes -o HostKeyAlgorithms=+ssh-rsa -o PubkeyAcceptedAlgorithms=+ssh-rsa -i "$KEY" "$DATA/curves.json" "$DEST"
