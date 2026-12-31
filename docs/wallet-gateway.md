# The wallet gateway (design sketch)

Status: **step 1 built and proved on testnet 9, 2026-12-31.** `primechain-next-gateway`, with health,
status, account, holdings, history, latest, block and submit. Not yet installed as a service, and no
public name or certificate yet (step 2).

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

| Method and path | Answers from |
|---|---|
| `GET /v1/health` | the process itself |
| `GET /v1/status` | `StatusRequest`: height, network, frontier, tip hash |
| `GET /v1/account/{address}` | the node's `AccountRequest`, every page walked, returned once: main balance, ring awards, counts, and the truncation flag |
| `GET /v1/account/{address}/history?before=&limit=` | `HistoryRequest`, paged with its own cursor |
| `GET /v1/account/{address}/notes` | `NotesRequest` |
| `GET /v1/block/{height-or-hash}?full=` | `BlockRequest` |
| `GET /v1/latest?count=` | `LatestRequest` |
| `GET /v1/rings` | `RingsRequest` |
| `GET /v1/banks` | `BanksRequest` |
| `GET /v1/supply` | `SupplyRequest` |
| `GET /v1/parameters` | `GovernanceRequest` |
| `POST /v1/submit` | relays signed transaction bytes to the node, returns its verdict |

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
  55 KB) with `next_after`, using the node's own cursor, so paging costs one round trip per page and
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

## Open questions

- nginx in front, or TLS inside the process with OpenSSL (which we already link)? Proposed: nginx,
  because it is far less code we have to get right.
- Does the gateway run on val2 beside the existing follower, or does a thin-client gateway deserve
  its own machine once there is one?
- Should the daemon carry account totals, so a balance is one answer instead of 33? (The 3 s above.)
- A short cache for account summaries, if many clients ask at once -- weighed against showing a stale
  balance right after a payment.
