// The waiting lists of transfers, notes and bank transactions: which goes first, and which makes room when a
// list is full (2026-12-27). Local policy, not a rule of the chain: a block is valid in any order that applies.
// What counts is the fee per piece (Engine::piecesOf), since pieces are what a block has little of: a small
// payment at the smallest fee goes before a list of a thousand outputs at the same fee. Each sender's own
// transactions keep their nonce order; of two with one nonce the better paying is tried first. Equal ones go
// in the order they arrived.
#include "primechain_next/engine.hpp"

#include <algorithm>
#include <queue>

namespace primechain::next {

namespace {

const Address& payer(const Transfer& t) { return t.sender; }
const Address& payer(const NoteTx& n) { return n.signer; }
const Address& payer(const BankTx& b) { return b.signer; }

using Rate = Engine::FeeRate;
// Fees are below 2^100 and pieces below 2^21, so the products fit.
bool lower(const Rate& a, const Rate& b) { return a.fee * b.pieces < b.fee * a.pieces; }

struct Item {
    std::uint64_t nonce;
    Rate rate;
    std::size_t index;  // in the list: the order of arrival
};
using Lines = std::map<Address, std::vector<Item>>;  // by sender

void inNonceOrder(Lines& lines) {
    for (auto& [who, items] : lines)
        std::sort(items.begin(), items.end(), [](const Item& x, const Item& y) {
            if (x.nonce != y.nonce) return x.nonce < y.nonce;
            if (lower(x.rate, y.rate) != lower(y.rate, x.rate)) return lower(y.rate, x.rate);
            return x.index < y.index;
        });
}

}  // namespace

template <class T>
Engine::FeeRate Engine::feeRate(const T& t) { return {t.fee.raw(), piecesOf(t)}; }

// The list in the order a block takes it: of each sender's next one, the best paying first.
template <class T>
std::vector<T> Engine::byFee(const std::vector<T>& list) {
    Lines lines;
    for (std::size_t i = 0; i < list.size(); ++i) lines[payer(list[i])].push_back({list[i].nonce, feeRate(list[i]), i});
    inNonceOrder(lines);
    using Head = std::pair<const std::vector<Item>*, std::size_t>;
    auto after = [](const Head& x, const Head& y) {
        const Item &a = (*x.first)[x.second], &b = (*y.first)[y.second];
        if (lower(a.rate, b.rate) != lower(b.rate, a.rate)) return lower(a.rate, b.rate);
        return a.index > b.index;
    };
    std::priority_queue<Head, std::vector<Head>, decltype(after)> heads(after);
    for (const auto& [who, items] : lines) heads.push({&items, 0});
    std::vector<T> out;
    out.reserve(list.size());
    while (!heads.empty()) {
        const Head h = heads.top();
        heads.pop();
        out.push_back(list[(*h.first)[h.second].index]);
        if (h.second + 1 < h.first->size()) heads.push({h.first, h.second + 1});
    }
    return out;
}

// Whether `t` may wait: there is room, or it pays more per piece than what would have to leave for it (which
// then leaves, if `evict`). A transaction is worth no more than those its sender has waiting before it, and one
// that cannot be included as things are (a nonce is missing before it, or a better one has the same) nothing.
template <class T>
bool Engine::roomFor(std::vector<T>& list, WaitingList which, std::uint64_t& dropped, const T& t, bool evict, std::string& error) {
    const auto cap = static_cast<std::size_t>(parameter(Param::TransfersPerBlock));
    const std::size_t size = encode(t).size();
    if (list.size() < cap && waiting_bytes_[which] + size <= kMaxWaitingBytes) return true;
    const Rate mine = feeRate(t);
    auto busy = [&] {
        error = "busy: the mempool is full (parameter 8, or 32 MB), and what waits in it pays at least as much for its " +
                std::to_string(static_cast<unsigned long long>(mine.pieces)) + " pieces: try later or with a higher fee";
        return false;
    };
    if (const auto& floor = waiting_floor_[which]; floor && !lower(*floor, mine)) return busy();

    std::map<Address, std::set<std::uint64_t>> elsewhere;  // nonces waiting in the other lists
    auto note = [&](const Address& a, std::uint64_t n) { elsewhere[a].insert(n); };
    if (which != kWaitTransfers) for (const auto& x : pending_transfers_) note(x.sender, x.nonce);
    if (which != kWaitNotes) for (const auto& x : pending_notes_) note(x.signer, x.nonce);
    if (which != kWaitBanks) for (const auto& x : pending_banks_) note(x.signer, x.nonce);
    for (const auto& x : pending_ring_commits_) note(x.discoverer, x.nonce);
    for (const auto& x : pending_ring_payees_)
        if (const RingEntry* r = registry_.ring(x.ring)) note(r->payees.back().second, x.nonce);
    for (const auto& x : pending_puzzles_)
        if (x.kind == PuzzleKind::Commit) note(x.solver, x.nonce);
    for (const auto& x : pending_cash_)
        if (cashSigned(x.kind)) note(x.buyer, x.nonce);

    struct Worth {
        Rate rate;
        std::size_t depth;  // how many of its sender's are before it
        std::size_t index;
    };
    auto valued = [&](Lines& lines) {
        inNonceOrder(lines);
        std::vector<Worth> all;
        all.reserve(list.size() + 1);
        for (const auto& [who, items] : lines) {
            const auto e = elsewhere.find(who);
            std::uint64_t next = nonce(who) + 1;
            std::optional<Rate> worth;  // of the line so far
            bool gap = false;
            for (std::size_t i = 0; i < items.size(); ++i) {
                const Item& x = items[i];
                while (next < x.nonce && e != elsewhere.end() && e->second.count(next)) ++next;
                if (x.nonce > next) gap = true;
                if (gap || x.nonce < next) {
                    all.push_back({Rate{0, 1}, i, x.index});
                    continue;
                }
                if (!worth || lower(x.rate, *worth)) worth = x.rate;
                all.push_back({*worth, i, x.index});
                ++next;
            }
        }
        return all;
    };
    Lines lines;
    for (std::size_t i = 0; i < list.size(); ++i) lines[payer(list[i])].push_back({list[i].nonce, feeRate(list[i]), i});
    if (!waiting_floor_[which] && !list.empty()) {
        // Of the list alone, without `t`: nothing is known of `t` yet, not even its signature.
        const auto now = valued(lines);
        waiting_floor_[which] = std::min_element(now.begin(), now.end(), [](const Worth& x, const Worth& y) { return lower(x.rate, y.rate); })->rate;
        if (!lower(*waiting_floor_[which], mine)) return busy();
    }
    lines[payer(t)].push_back({t.nonce, mine, list.size()});
    std::vector<Worth> all = valued(lines);
    const std::size_t self = list.size();
    // The first to leave: the least worth; of equal ones the newcomer, then the last of the longest line.
    std::sort(all.begin(), all.end(), [&](const Worth& x, const Worth& y) {
        if (lower(x.rate, y.rate) != lower(y.rate, x.rate)) return lower(x.rate, y.rate);
        if ((x.index == self) != (y.index == self)) return x.index == self;
        if (x.depth != y.depth) return x.depth > y.depth;
        return x.index > y.index;
    });
    std::set<std::size_t> leave;
    std::size_t freed = 0;
    auto enough = [&](std::size_t spare, std::size_t spare_bytes) {
        return list.size() - leave.size() + 1 + spare <= cap && waiting_bytes_[which] - freed + size + spare_bytes <= kMaxWaitingBytes;
    };
    // One in a hundred more than needed, so that this does not run at every arrival.
    for (const auto& x : all) {
        if (x.index == self || enough(cap / 100, kMaxWaitingBytes / 100)) break;
        leave.insert(x.index);
        freed += encode(list[x.index]).size();
    }
    if (!enough(0, 0)) return busy();
    if (!evict) return true;
    for (const std::size_t i : leave) {
        const Bytes enc = encode(list[i]);
        waiting_since_.erase(sha3(enc));
        waiting_bytes_[which] -= enc.size();
        if (const auto it = waiting_by_.find(payer(list[i])); it != waiting_by_.end() && --it->second == 0) waiting_by_.erase(it);
    }
    dropped += leave.size();
    std::size_t at = 0;
    std::erase_if(list, [&](const T&) { return leave.count(at++) > 0; });
    waiting_floor_ = {};
    return true;
}

template std::vector<Transfer> Engine::byFee(const std::vector<Transfer>&);
template std::vector<NoteTx> Engine::byFee(const std::vector<NoteTx>&);
template std::vector<BankTx> Engine::byFee(const std::vector<BankTx>&);
template bool Engine::roomFor(std::vector<Transfer>&, WaitingList, std::uint64_t&, const Transfer&, bool, std::string&);
template bool Engine::roomFor(std::vector<NoteTx>&, WaitingList, std::uint64_t&, const NoteTx&, bool, std::string&);
template bool Engine::roomFor(std::vector<BankTx>&, WaitingList, std::uint64_t&, const BankTx&, bool, std::string&);

}  // namespace primechain::next
