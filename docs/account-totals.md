# One answer for a balance (design note, 2027-01-01)

Status: **shape B agreed and built, 2027-01-01.** Nothing here changes a consensus rule, the wire
format or the public port: it is an addition to the follower's index and one new local query.

## The problem, in numbers

A wallet asking the gateway for a balance waits about four seconds:

| date | holdings | pages | time |
|---|---|---|---|
| 2026-12-31 | 32,445 | 33 | 3.1 s |
| 2027-01-01 | 45,838 | 46 | 3.9 s |

The public port answers `ACCOUNT_REQUEST` with at most `wire::kMaxHoldings` = 1,000 holdings and a
cursor. To show one number the gateway walks every page, adds the amounts up and throws the holdings
away. The cost grows with the account, and an account grows by one holding for every ring prime
issued while it holds anything below that prime, which on testnet 9 is all the time. Four seconds
today is eight seconds later this month.

It is not the gateway's fault and the gateway cannot fix it. A cache would hide it at the price of
showing a stale balance right after a payment, which is the one moment a wallet must be right.

## Why the validator does not simply keep a total

Because ring awards are **computed from the rows and never written** (`assets.hpp`, R13):

```
owned(X, a, t) = due(X, a) + net transfers of X by a up to the end of block t
```

A new ring prime pays every owner of every prime below it. Keeping a stored total per address would
turn the arrival of one row into a write for every owner of the primes beneath it, which is exactly
the work the derived form was chosen to avoid. The validator does not even materialise the award
list unless `report_changes` is on.

So the total does not belong in consensus state.

## Where it does belong: the follower's index

The follower already sees every balance change, one `query::Event` per change, ring awards included
(`engine_mining.cpp` emits a `RingAward` change per owner per new prime when `report_changes` is on,
which is how a follower runs). And there is already a precedent for exactly this:

- **`Index::credits_`** -- every credit summed by kind, cause and ring, held in memory, updated one
  event at a time by `addCredit`, rebuilt from `events.ix` when the index opens, and correct after a
  rollback because `truncate` reopens.
- **`Index::by_address_`** -- the `events.ix` offsets of every address, in memory. Today that is
  4.7 MB at height 61,000.

A per-address summary is the same shape as `credits_`, keyed by address instead of by kind.

What makes it exact rather than approximate is a guarantee the index already enforces: `Index::add`
refuses to write a height unless **the events of each (asset, address) sum to the change of that
balance in the ledger**. Summing signed event amounts is therefore not an estimate of the balance; it
is the balance, checked against the ledger at every block.

## Three shapes, and which one to take

**A. Totals only.** Per (address, ring): one `Amount`. Cheapest in memory and in code. It answers
"what is my balance" and cannot answer "over how many primes", because knowing whether an asset is at
zero needs that asset's own balance.

**B. Per (address, asset) balances.** Memory proportional to the number of holdings on the chain.
This answers the summary *and* the holdings pages, so the gateway stops walking the public port for
reads altogether and needs `--connect` only to submit. One round trip for a balance; one per page for
holdings, straight from the index.

**C. The same as B, in LMDB instead of memory.** No memory growth, a table on disk. `lmdb` is already
linked and the state store already uses it. More code, and the index's four derived files gain a fifth
thing that has to be rebuilt and repaired with them.

**Recommended: B, with C when memory says so.** Three reasons. It removes the walk rather than making
it cheaper. Its memory is proportional to the number of holdings, which is the same quantity that
already drives `events.ix` and `by_address_`, so it adds a constant factor and not a new kind of
growth. And if that factor ever hurts, C is the same design with a different container, decided by a
measurement rather than a guess.

The cost to weigh against that: roughly 60 bytes per holding, so about 2.7 MB for an account of
45,838, and a scan of `events.ix` when the index opens, which today is 53 MB. The follower runs under
`MemoryMax=400M`.

## The new query

The query socket gets one more request. Type **76** is the next free number (53-67 are in use, plus
69, 74 and 75).

- Request: the address; optionally a ring, to ask about one; optionally a cursor, when holdings are
  wanted as well as the summary.
- Answer: height and tip; per ring the total and the count; nonce, next nonce, whether the key is
  registered, the piece fee; and, when asked for, one page of holdings with the next cursor.

It must not be called `AccountRequest`: `wire::AccountRequest` is the public-port one and the two
would be confused forever. `SummaryRequest` or `HoldingsRequest`.

The gateway then answers `/v1/account/{address}` and `/v1/account/{address}/holdings` from the query
socket, with the public port kept only for submissions.

## What does not change

Consensus, the wire format, the public port, `wire::Account`, `wire::kMaxHoldings`, and
`Daemon::accountOf`. A thin client that talks to a node on 9339 without a gateway pages exactly as it
does today. This is an index and a local query, nothing more.

## How it gets proved

The index is already required to be byte-identical to a rebuild, and the tests in
`next/tests/index_tests.cpp` check that. The same discipline applies here:

1. For every address on testnet 9, at several heights, the new answer must equal the walked answer
   exactly -- every ring total, every count. Not close: equal.
2. The same after `validator reindex`, and after a `truncate` and a replay, since a rollback must not
   leave a total behind.
3. A follower started from genesis and one started from a snapshot must agree.

## The decision, and what was built

**B**, agreed 2027-01-01.

- `Index::balances_`, an address's amount of every asset it owns above zero, and `Index::sums_`, the
  total and the count per ring. Both are updated one event at a time by `Index::addBalance`, beside
  `addCredit`, and rebuilt from `events.ix` when the index opens, so a rollback follows because
  `truncate` reopens. An asset spent down to nothing is erased, so memory follows the holdings that
  exist rather than the holdings that ever existed.
- `query::SummaryRequest` and `SummaryAnswer`, wire type **76**, answered by `answerSummary` in
  `query_socket.cpp`. `holdings` false asks for the totals alone; true adds one page, in asset order,
  from the same place.
- The gateway's `/v1/account/{address}` and `/v1/account/{address}/holdings` now come from the index.
  The JSON fields were unchanged at this step (renamed later the same day, docs/wallet-gateway.md); `truncated` is
  always false because nothing is truncated any more. `--connect` is now needed **only to submit**.

### On testnet 9, 2027-01-01

The follower and gateway on val2 were put on the new binaries and restarted. The index rebuilt its
totals from `events.ix` as it opened, in the same 10 ms the store check already took, so the rebuild
costs nothing noticeable at 63,569 blocks.

**A balance went from 3.9 s to 0.144 s**, and most of what is left is the TLS handshake and the hop
between machines. The answer is the same answer: running the old binary beside the new one on a second
port, the walked answer and the index answer at height 63,583 were **byte for byte identical** --
total 14,421,082,697, ring 0 count 24,774, ring 1 count 24,690, 49,464 holdings -- and so was the first
holdings page (55,203 bytes, the same `next_after`). Paging over the live chain has no overlap, page 2
begins strictly after page 1, and each page is in asset order.

The memory it costs: the index's own estimate of what it holds went from 4.7 MB to 52.5 MB, and the
follower's cgroup peak is **119 MB against its 400 MB cap**. (`ps` shows 250 MB RSS, but that counts
the state store's file-backed map, which is shared rather than the follower's own.) So there is room,
and option C is not needed yet -- but this is the number to watch, and the trigger for it.

History, blocks, latest, the error cases and a real signed submission were all checked again
afterwards and are unchanged.

Proved in `next/tests/index_tests.cpp`: for every address, the index's ring totals and counts must
equal the sums the test has already checked against the ledger itself; the holdings must page through
in order, seven at a time, exactly once, with nothing missed and nothing twice; and an index reopened
from `events.ix` must carry the same totals as the one kept current block by block.
