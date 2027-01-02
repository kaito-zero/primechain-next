# The wallet gateway (design sketch)

Status: **steps 1, 2 and 3 built and tried against testnet 9, 2026-12-31 and 2027-01-01.**
`primechain-next-gateway` serves health, status, account, holdings, history, latest, block and submit,
and runs as a service on val2 behind nginx at **https://api.primechainlabs.com/v1/**. Step 3 (supply,
rings, parameters, notes, banks) and the field names below are live since 2027-01-01. `/v1/supply` was
switched off for some hours on 2027-01-02, until the follower kept running counts; see step 3.

## Why it has to exist

A thin client (a phone, a browser, a small desktop app) can reach a node's **public port 9339**.
Over that port the node answers `AccountRequest` with a cursor-paged `Account`: the address's
holdings a page at a time. One balance for an address with many primes costs roughly twenty
round trips, and the port answers nothing else a wallet wants.

Everything else a wallet screen needs -- status, an address's history with a running balance,
a block, the ring list, the bank list, notes, supply, the voted parameters, rewards, puzzles --
is answered only over the **query socket**, which is local to the machine running the node. That
is why `primechain-next-explorer` and `primechain-next-curves` run beside the val2 follower.

So the gateway is the piece that turns local query-socket answers into one HTTP answer per
screen, for clients that are not on the machine. Without it, a phone app can show a balance
slowly and nothing more.

## What it is not

- **It holds no keys and signs nothing.** A client signs locally with our own code; the gateway
  relays finished bytes.
- **It adds no chain-reading logic.** Every fact it serves comes from the follower's own answers,
  the same discipline as the curve service and as kaito-zero/primescan for v1.
- **It is not part of consensus** and no rule depends on it.
- **It is not required.** The CLI wallet keeps talking to port 9339 directly.

## What a client may and may not trust

A thin client trusts the gateway for what it *displays*. The app must say so plainly rather than
implying the phone verified anything.

Three things keep that honest:

1. **Every answer carries the height and block hash it was computed at.** A later version of the
   app can follow block headers itself and check what it was told.
2. **Spending never trusts the gateway.** The phone builds the transaction and signs it with
   ML-DSA-65 and Ed448 from our own code; the gateway only forwards the bytes and reports whether
   the node accepted them.
3. **The app takes a list of gateway URLs, not one.** No single server becomes the network's front
   door. Later these could be published on chain the way a bank's service record is.

## Endpoints, first version

JSON only; no HTML (the website's live pages stay separate).

| Method and path | What it answers |
|---|---|
| `GET /v1/health` | the process itself |
| `GET /v1/status` | network, height, tip, genesis, build, both frontiers, curve work, the index |
| `GET /v1/latest?count=` | the newest blocks, each with its height and hash |
| `GET /v1/block/{height-or-hash}?full=1` | one block; `full` adds its contents |
| `GET /v1/account/{address}` | `main_total`, `by_ring`, `holding_count` (every ring), `next_nonce`, `key_registered`, `piece_fee` |
| `GET /v1/account/{address}/holdings?after=&limit=` | `ring`, `asset`, `index`, `amount` |
| `GET /v1/account/{address}/history?before=&limit=` | events, newest first, with the running balance |
| `GET /v1/account/{address}/notes?after=` | the address's open notes: paid, outstanding, overdue, next payment |
| `GET /v1/account/{address}/banks?after=&full=1` | the banks, with this address's deposit at each and its redemptions |
| `GET /v1/banks?after=&full=1` | the banks: state, terms, `deposit_addresses`, the desk's endpoint and key |
| `GET /v1/rings?after=` | the rings and any lien, diversion or auction on them |
| `GET /v1/supply` | the chain's money |
| `GET /v1/parameters` | every parameter with its history, and the proposals |
| `POST /v1/submit` | relays signed transaction bytes to the node, returns its verdict |

Rules that hold everywhere (agreed by the founder 2027-01-01, before any client was written):

- **Amounts and primes are strings**, in the smallest unit: `"1000000"` is 1 P. Rates are basis points.
- **Every chain answer names its block**: `height` and `tip`. `latest` does it per block, `block` as `hash`.
- **Paging is `more` and `next`.** When `more` is true, send `next` back unchanged as the route's cursor
  (`before` for history, `after` elsewhere). A damaged cursor is a 400, never page one again.
- **A prime is written flat**: `ring`, `asset`, `index`.
- **An address appears only in the path**, never in a query parameter, because the log hides the path form.

## Shape

- A new client, `next/clients/gateway.cpp` -> `primechain-next-gateway`, reusing `client.cpp`'s
  `ask()` exactly as `curves.cpp` does. No second protocol implementation, no new language.
- **Binds 127.0.0.1 only.** TLS, the public name and rate limiting come from a reverse proxy in
  front of it, not from this process.
- Caps on request body, page size and concurrent requests.
- **Logs no addresses.** Counts and status codes only: an address is a user's identity, and a
  gateway that logs them becomes a surveillance point.

## TLS and the name

Android refuses cleartext HTTP by default, and so it should. That needs a name and a certificate:
`api.primechainlabs.com` pointing at val2, a Let's Encrypt certificate, and nginx in front. Two
things are needed from the founder for that: a DNS record, and permission to install nginx on val2.

## Order of work

1. `gateway.cpp` with health, status, account, history, latest and block, **and `POST /v1/submit`**,
   plus tests. Submit is in from the start (founder, 2026-12-31) so the whole path can be proved
   from the Linux wallet before any phone code exists.
2. The name, the certificate and the proxy.
3. The remaining read endpoints.

The same gateway serves a browser wallet later without change, so none of this is spent only on
the phone.

## What step 1 found

**An account answer had to be split in two.** The first version returned every holding in one answer.
Against the founder's own address that was **32,445 holdings, 1.8 MB, 1.7 s** -- which a phone must
never be asked to carry to show a balance. So:

- `GET /v1/account/{address}` walks every page over the loopback connection and returns **only the
  summary**: totals and counts per ring, nonce, next nonce, whether the key is registered, the piece
  fee, height and tip. That is **375 bytes** for the same account.
- `GET /v1/account/{address}/holdings?after=ring,asset,index` returns one page (1,000 holdings, about
  55 KB) with `next`, using the node's own cursor, so paging costs one round trip per page and
  nothing is walked twice.

**The balance costs 3 seconds.** Walking 33 pages over loopback takes about 3 s at 32,000 holdings, and
it grows with the account. The gateway cannot fix this: the right fix is for the daemon to carry the
totals in `AccountRequest`, so a balance is one answer rather than 33. Until then a wallet shows a
balance in about three seconds. No cache was added on purpose: a stale balance just after a payment
would be worse than a slow one.

**The submit path was proved end to end** with a signed transfer from a fresh key: the gateway relayed
it and the node's verdict came back unchanged ("the sender does not hold the inputs"), which shows the
signature verified and only the funds were missing. A frame signed for another network, a truncated
frame, a non-submission type and an oversized body are each refused by the gateway without reaching
the node. The log was checked for the address and does not contain it.

## What step 2 built (2027-01-01)

The gateway is now a service on val2 behind nginx, reachable at **https://api.primechainlabs.com/v1/**.

- **DNS.** primechainlabs.com is served by `ns1.worldnic.com` and `ns2.worldnic.com`, so the live zone
  is held at Network Solutions and the cPanel zone editor on the web host is **not** authoritative for
  it -- a record added only in cPanel would be ignored. One A record, `api` -> 137.184.129.231, added
  at Network Solutions by the founder.
- **Firewall.** val2's ufw had no rule for 80 or 443, which is why the name resolved but nothing
  answered. Both opened. Port 80 carries only the ACME proof and a redirect, and stays open because
  Let's Encrypt re-proves the name at every renewal.
- **Certificate.** Let's Encrypt by `certonly --webroot -w /var/www/html`, key type **ECDSA P-384**
  rather than certbot's default P-256, since NIST deprecated curves below 384 bits on 30 December 2026.
  The ACME account carries **no email address**: nothing of the founder's goes to an outside service.
  The trade is no expiry warnings by mail, which the renewal timer is meant to make unnecessary.
  `certbot renew --dry-run` passes, so the webroot path works and renewal is not a surprise in March.
- **Service.** `pcnext-gateway.service`, running as user `pcnext` -- the follower's own user, which is
  what gives it the query socket at mode 0660 without widening anything. `MemoryMax=200M`,
  `Restart=on-failure`, `ProtectSystem=strict`, `ProtectHome`, `NoNewPrivileges`,
  `RestrictAddressFamilies=AF_UNIX AF_INET`. It listens on 127.0.0.1:8640 and nothing else.
- **nginx**, `sites-available/pcnext-gateway`: port 80 redirects, port 443 terminates TLS (1.2 and
  1.3) and proxies to the gateway. `client_max_body_size 5m`, so the gateway's own 4 MiB limit is the
  one that speaks rather than nginx's default 1 MiB. HSTS at 180 days.
- **gzip on JSON**, which matters more than it sounds: a holdings page is **55,204 bytes plain and
  5,492 gzipped**, a tenfold saving on exactly the answer a phone fetches again and again.
- **No request logging for this name, on either port.** A wallet address is part of the request path,
  so nginx logging it would undo the care the gateway takes not to. `access_log off` in both server
  blocks. Checked afterwards by asking for the founder's own account over plain HTTP and over TLS: the
  address appears in neither nginx log nor the journal, and the gateway's own line reads
  `GET /v1/account/_ -> 200`.

Proved from val1 over the public internet: health; status (height 61,207, build b9d1b0bef530); the
account summary (377 bytes); a holdings page with and without gzip; a block; a 404; a 405; and
**submit** -- the same signed transfer as in step 1, sent as hex and as raw bytes, returning the node's
verdict unchanged, and a frame signed for testnet 8 refused with 400 before it reached the node.

One snag worth recording: nginx 1.24 on Ubuntu 24.04 wants `listen 443 ssl http2;`. The `http2 on;`
form is 1.25 and later, and nginx refuses to load with it.

Two gaps in the first version of this were then closed the same day.

**Rate limits.** Nothing stopped a client making a validator do disk reads as fast as it liked. Reads
are now capped at 10 a second per address with a burst of 30, and submissions at 1 a second with a
burst of 5, both answering **429 in JSON** rather than nginx's HTML page, with at most 8 connections at
once from one address. Checked: 80 reads down one connection gave 31 answers and 49 refusals, twelve
submissions in a row gave six and six, and a real paged holdings walk of twelve pages passed without a
single refusal, which is the case that had to keep working. The zones live in
`conf.d/pcnext-gateway-limits.conf` because `limit_req_zone` belongs to the http context. They hold
client addresses in memory for the length of the window and write nothing down.

**A certificate check.** certbot renews twice a day on its own; what was missing was any sign that the
renewal is still happening, since a silent failure would surface as a dead API in April.
`pcnext-gateway-cert-check.timer` runs weekly, writes the days remaining to
`/var/lib/pcnext-gateway/cert-status`, and fails loudly in the journal under 21 days. It read 89 days
on the day it was installed.

The balance is now **3.9 s** for the founder's address, which holds 45,838 primes -- up from 3.1 s at
32,445 on 31 December. It grows with the account, as expected, which is the argument for daemon-side
totals below.

## Open questions

- Does the gateway run on val2 beside the existing follower, or does a thin-client gateway deserve
  its own machine once there is one?
- Should the daemon carry account totals, so a balance is one answer instead of 46? Designed in
  [`account-totals.md`](account-totals.md) (2027-01-01): the answer is that it belongs in the
  follower's index, not in consensus state, because ring awards are derived and never written. One
  decision open there.
- A short cache for account summaries, if many clients ask at once -- weighed against showing a stale
  balance right after a payment.
- Nothing *tells anybody* when the certificate check complains. The check below writes to the journal
  and to a status file on val2, which is only read if someone looks. The honest fixes are to report
  the days remaining on `/v1/health`, or to add the number to the status the site already publishes.
- Whether the read rate of 10/s per address is right. It was chosen to let a paged holdings walk
  through untouched while stopping a flood; a client with a very large account could still meet it.

## The files on val2, for rebuilding it

`/etc/systemd/system/pcnext-gateway.service`:

```
[Unit]
Description=PrimeChain Next wallet gateway (HTTP/JSON for thin clients, testnet 9; nginx in front does TLS)
After=network-online.target pcnext-follower.service
Wants=pcnext-follower.service

[Service]
Type=simple
User=pcnext
Group=pcnext
WorkingDirectory=/var/lib/pcnext
ExecStart=/opt/pcnext/bin/primechain-next-gateway \
    --listen 127.0.0.1:8640 \
    --query /var/lib/pcnext/follower/query.sock \
    --network pcnext-testnet-9 \
    --connect 127.0.0.1:9339
Restart=on-failure
RestartSec=5
MemoryMax=200M
Nice=10
NoNewPrivileges=true
PrivateTmp=true
ProtectSystem=strict
ProtectHome=true
ProtectKernelTunables=true
ProtectControlGroups=true
RestrictAddressFamilies=AF_UNIX AF_INET

[Install]
WantedBy=multi-user.target
```

`/etc/nginx/sites-available/pcnext-gateway`, symlinked into `sites-enabled`:

```
# TLS front for the wallet gateway. The gateway itself listens on 127.0.0.1:8640
# and is never reachable from outside except through here.

server {
    listen 80;
    listen [::]:80;
    access_log off;

    server_name api.primechainlabs.com;

    # Let us Encrypt renews over plain HTTP; everything else goes to TLS.
    location /.well-known/acme-challenge/ {
        root /var/www/html;
    }

    location / {
        return 301 https://$host$request_uri;
    }
}

server {
    listen 443 ssl http2;
    listen [::]:443 ssl http2;
    server_name api.primechainlabs.com;

    ssl_certificate     /etc/letsencrypt/live/api.primechainlabs.com/fullchain.pem;
    ssl_certificate_key /etc/letsencrypt/live/api.primechainlabs.com/privkey.pem;
    ssl_protocols TLSv1.2 TLSv1.3;
    ssl_prefer_server_ciphers off;
    ssl_session_cache shared:pcnext_tls:5m;
    ssl_session_timeout 1h;

    add_header Strict-Transport-Security "max-age=15552000" always;

    # A wallet address appears in the request path, so nothing here is logged.
    # The gateway takes the same care; see docs/wallet-gateway.md.
    access_log off;

    client_max_body_size 5m;

    gzip on;
    gzip_types application/json;
    gzip_min_length 512;
    gzip_proxied any;

    # A client that misbehaves can make a validator do disk reads, so both
    # reads and submissions are capped per address. A wallet asking for a
    # balance walks many holdings pages in a row, hence the wide burst on
    # reads; a wallet submits rarely, hence the narrow one on submit.
    limit_req_status 429;
    limit_conn_status 429;
    limit_conn pcnext_conn 8;

    # Everything else here answers JSON, so the refusal does too.
    error_page 429 = @too_many;
    location @too_many {
        default_type application/json;
        add_header Cache-Control "no-store" always;
        return 429 "{\"error\":\"too many requests\"}";
    }

    location / {
        limit_req zone=pcnext_api burst=30 nodelay;

        proxy_pass http://127.0.0.1:8640;
        proxy_http_version 1.1;
        proxy_set_header Host $host;
        proxy_set_header Connection "";
        proxy_connect_timeout 5s;
        proxy_read_timeout 30s;
        proxy_send_timeout 30s;
    }

    location = /v1/submit {
        limit_req zone=pcnext_submit burst=5 nodelay;

        proxy_pass http://127.0.0.1:8640;
        proxy_http_version 1.1;
        proxy_set_header Host $host;
        proxy_set_header Connection "";
        proxy_connect_timeout 5s;
        proxy_read_timeout 30s;
        proxy_send_timeout 30s;
    }
}
```

`/etc/nginx/conf.d/pcnext-gateway-limits.conf`:

```
# Rate limits for the wallet gateway. These must live in the http context,
# which is why they are here and not in sites-available/pcnext-gateway.
#
# The keys are client addresses held in shared memory for the length of the
# window only. Nothing is written to disk and nothing is logged.

limit_req_zone  $binary_remote_addr zone=pcnext_api:10m    rate=10r/s;
limit_req_zone  $binary_remote_addr zone=pcnext_submit:10m rate=1r/s;
limit_conn_zone $binary_remote_addr zone=pcnext_conn:10m;
```

`/opt/pcnext/bin/gateway-cert-check.sh`:

```sh
#!/bin/sh
# How many days are left on the gateway certificate.
#
# certbot renews on its own twice a day, so this is not the renewal. It is the
# check that the renewal is in fact happening: a silent failure would otherwise
# show up as a dead API ninety days later.
#
# Writes the number of days to /var/lib/pcnext-gateway/cert-status and says so
# in the journal, loudly when the margin is thin.

set -eu

CERT=/etc/letsencrypt/live/api.primechainlabs.com/cert.pem
STATUS=/var/lib/pcnext-gateway/cert-status
WARN_DAYS=21

if [ ! -r "$CERT" ]; then
    echo "gateway certificate $CERT is missing or unreadable" >&2
    printf "error missing %s\n" "$(date -u +%Y-%m-%dT%H:%M:%SZ)" > "$STATUS"
    exit 1
fi

END=$(openssl x509 -enddate -noout -in "$CERT" | cut -d= -f2)
END_EPOCH=$(date -d "$END" +%s)
NOW_EPOCH=$(date -u +%s)
DAYS=$(( (END_EPOCH - NOW_EPOCH) / 86400 ))

printf "%s %s %s\n" "$DAYS" "$(date -u -d "$END" +%Y-%m-%dT%H:%M:%SZ)" "$(date -u +%Y-%m-%dT%H:%M:%SZ)" > "$STATUS"

if [ "$DAYS" -lt "$WARN_DAYS" ]; then
    echo "gateway certificate expires in $DAYS days ($END): renewal may have stopped working" >&2
    exit 1
fi

echo "gateway certificate expires in $DAYS days ($END)"
```

`/etc/systemd/system/pcnext-gateway-cert-check.service`:

```
[Unit]
Description=Check how many days are left on the wallet gateway certificate

[Service]
Type=oneshot
Nice=19
ExecStart=/opt/pcnext/bin/gateway-cert-check.sh
```

`/etc/systemd/system/pcnext-gateway-cert-check.timer`:

```
[Unit]
Description=Weekly check of the wallet gateway certificate

[Timer]
OnCalendar=Mon 06:20 UTC
RandomizedDelaySec=600
Persistent=true

[Install]
WantedBy=timers.target
```

The certificate was issued with:

```
certbot certonly --webroot -w /var/www/html -d api.primechainlabs.com \
    --key-type ecdsa --elliptic-curve secp384r1 \
    --agree-tos --register-unsafely-without-email --non-interactive
```

## What step 3 built (2027-01-01)

`/v1/supply`, `/v1/rings`, `/v1/parameters`, `/v1/banks` and an address's `notes` and `banks`.

**The supply answer is not written twice.** The explorer already produced exactly this JSON behind its
`--json` flag, so the writer moved into `json_out.cpp` -- where the block and transfer writers already
live for the same reason -- rather than being written a second time in the gateway. The arithmetic
moved with it, as `supplyTotals`: what counts as newly issued (main-chain block rewards, the Fed tax,
and each ring's awards) and what merely moves primes that exist already. That distinction is a claim
about the chain's money, and an operator reading the explorer and a dashboard reading the gateway must
not be told different things.

**Proved by comparison, not by inspection.** The explorer built from the commit before the move was
kept, and both binaries were run against the live follower until they reported the same height, then
compared byte for byte before the field names were settled: `supply --json`, `supply` as text, `governance --json` and `governance` as
text are all identical. The text paths matter as much as the JSON, because the aggregates they print
now come from the shared function. The gateway's `/v1/supply` was then compared against the explorer's
`supply --json` at the same height and was identical too. Since then it differs by one field: the gateway
adds `tip`.

**`/v1/parameters` is deliberately not the explorer's governance page.** It serves every parameter with
the value in force and its whole history, plus the proposals on chain. The explorer also decodes every
vote to show who voted for what, which needs the validator set for the quorum and is a page rather
than a fact a wallet needs. That is a different answer, not a second copy of this one.

**A bad cursor is refused rather than ignored.** `paramNumber` falls back to its default on anything
that is not a number, which is right for a limit like `count` and wrong for a cursor: a client whose
`after` got damaged would re-read the first page for ever instead of being told. So `/v1/rings` returns
400 for a non-numeric, negative or over-long `after`, as `/v1/account/{a}/holdings` already did.

**The names were settled while nothing depended on them.** `total` became `main_total`, because it counts
the main chain only while `holding_count` beside it counts every ring. History said `index_height`, used
its own paging names and nested its primes; it now reads like the rest. The block hash was missing from
the new answers: the gateway asks for it by the answer's own height, so a block arriving in between
cannot mismatch the two (180 of 180 agreed on the live chain).

**Banks: the node's one `more` covers two lists.** It can mean the banks were cut or the redemptions
were. The cursor pages banks, so `more` is true only when the page of banks is full, and
`redemptions_more` says the other. Without an address the node lists every customer's redemptions, so
`/v1/banks` leaves them out unless `full=1`. `deposit_addresses` is always there: paying one is how a
customer opens an account.

**Supply was slow, and it slowed everyone.** The day it went live an answer took 4 to 6 seconds, and the
query socket serves one request at a time, so a `/v1/status` sent meanwhile took 4.7 seconds. The
follower read every row of every ring for each answer, to count rows by shape and to add up the ring
primes the Fed fund holds. Now the index keeps both: the fund's ring totals were already there
(docs/account-totals.md), and `Index::rowCounts` counts only the rows added since the last block. It is
held in memory; an index just opened counts from the start once, at its first block or first question.
`next_ring_mine_supply` compares every block's answer with the full walk, also between a batch and its
block, after a reopen and after a truncate.
On testnet 9, at heights 76,977 to 77,014, the old and the new follower
gave the same bytes eight times out of eight: 3.2 to 7.5 seconds before, 0.01 to 0.05 after.

**The writers now have tests**, which they never had: 159 checks, including the supply sums against hand
arithmetic (sent, received and fee lines are never issuance), optional blocks appearing only where they
apply, the paging rule on a full page of banks against a full page of redemptions, a customer's answer
carrying none of the bank's own books, and values past 64 bits.
