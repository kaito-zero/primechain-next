// The payment planner, moved here out of next/clients/wallet.cpp on 2027-01-01 so the phone and the
// desktop wallet plan a payment the same way rather than twice. The body is the wallet's own, moved
// unchanged but for two things: the names Line and Planned became PaymentLine and PlannedTransfer,
// and the network id is now a parameter instead of a lookup in the wallet's command-line options,
// which was the only thing in here that knew it lived in a wallet.
//
// next/tests/payment_plan_tests.cpp keeps a frozen copy of the original and requires both to return
// byte-identical transfers, so "moved unchanged" is a checked claim and not a hope. Ring coins came
// later (2027-01-02): with main-chain coins only, the plan is still the original's.
#include "primechain_next/payment_plan.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <tuple>

namespace primechain::next {

// Plans transfers that pay `lines` from the holdings `coins` allows, fewest assets first (largest holdings
// first), a line never split between transfers, at most `max_outputs` outputs and `max_inputs` assets per
// transfer. Transfer i gets nonces[i]. Empty with `error` if funds are short.
// The fee is `rate` for each piece: each output, one prime to one receiver, and `extra` more (a note or a bank
// transaction: 2). It comes from one holding (the engine takes it in one asset), so how many outputs there are
// and what is left to pay with depend on each other: a transfer is planned again until its fee covers it.
std::vector<PlannedTransfer> planPayment(const std::vector<wire::AccountHolding>& hs, const std::vector<PaymentLine>& lines, const Amount& rate,
                          std::size_t max_outputs, std::size_t max_inputs, const std::vector<std::uint64_t>& nonces, const Address& me,
                          const std::string& asset_only, const std::string& network_id, std::string& error, std::size_t extra, CoinChoice coins) {
    std::vector<wire::AccountHolding> pool;
    for (const auto& h : hs)
        if ((!coins.ring || h.ring == *coins.ring) && h.amount != Amount(0) && (asset_only.empty() || h.asset.get_str() == asset_only)) pool.push_back(h);
    std::stable_sort(pool.begin(), pool.end(), [](const auto& x, const auto& y) {
        if ((x.ring == 0) != (y.ring == 0)) return x.ring == 0;  // every main-chain coin before any ring coin
        return y.amount < x.amount;
    });
    // What transfers already planned took, by place in the pool: only what is touched, as an account may hold
    // 200,000 primes.
    std::map<std::size_t, Amount> spent;
    std::size_t start = 0;  // everything before it is spent
    struct Open {
        std::map<std::size_t, Amount> taken;  // by place in the pool, the fee included
        std::vector<TransferOutput> outputs;
        std::size_t payer{0};                 // the holding that pays the fee
        Amount fee;
        std::vector<const PaymentLine*> lines;
    };
    auto left = [&](const std::map<std::size_t, Amount>& taken, std::size_t i) {
        Amount a = pool[i].amount;
        if (const auto it = spent.find(i); it != spent.end()) a = *a.sub(it->second);
        if (const auto it = taken.find(i); it != taken.end()) a = *a.sub(it->second);
        return a;
    };
    // One transfer that pays these lines, with a fee for at least `pieces`.
    auto build = [&](const std::vector<const PaymentLine*>& paid, std::size_t pieces) -> std::optional<Open> {
        for (;;) {
            Open o;
            o.lines = paid;
            const auto fee = rate.mul(pieces);
            if (!fee) { error = "the fee is too large"; return std::nullopt; }
            o.fee = *fee;
            o.payer = start;  // the largest holding left that covers it
            while (o.payer < pool.size() && (left(o.taken, o.payer) < o.fee || left(o.taken, o.payer) == Amount(0))) ++o.payer;
            if (o.payer >= pool.size()) { error = "no single holding left covers the fee"; return std::nullopt; }
            o.taken[o.payer] = o.fee;
            std::size_t at = start;
            for (const PaymentLine* line : paid) {
                Amount want = line->amount;
                while (want != Amount(0)) {
                    while (at < pool.size() && left(o.taken, at) == Amount(0)) ++at;
                    if (at >= pool.size()) { error = "the holdings do not cover the payments and fees"; return std::nullopt; }
                    const Amount have = left(o.taken, at), t = have < want ? have : want;
                    o.taken[at] = *o.taken[at].add(t);
                    want = *want.sub(t);
                    o.outputs.push_back({pool[at].asset, t, line->to, pool[at].ring, pool[at].index});
                }
            }
            if (o.outputs.size() + extra <= pieces) return o;
            pieces = o.outputs.size() + extra;
        }
    };
    std::vector<PlannedTransfer> out;
    std::optional<Open> cur;
    auto close = [&]() {
        PlannedTransfer p;
        p.t.network_id = network_id;
        p.t.sender = me;
        std::map<std::tuple<std::uint64_t, Integer, std::uint32_t>, Amount> inputs;  // increasing (ring, prime, index)
        for (const auto& [i, amount] : cur->taken) {
            inputs[{pool[i].ring, pool[i].asset, pool[i].index}] = amount;
            if (pool[i].ring != 0) p.t.version = kTransferVersionRings;
            spent[i] = *spent[i].add(amount);
        }
        while (start < pool.size() && left({}, start) == Amount(0)) ++start;
        for (const auto& [asset, amount] : inputs) p.t.inputs.push_back({std::get<1>(asset), amount, std::get<0>(asset), std::get<2>(asset)});
        p.t.outputs = cur->outputs;
        p.t.fee_asset = pool[cur->payer].asset;
        p.t.fee_ring = pool[cur->payer].ring;
        p.t.fee_index = pool[cur->payer].index;
        p.t.fee = cur->fee;
        p.t.nonce = nonces.at(out.size());
        for (const PaymentLine* line : cur->lines) p.lines.push_back(line->number);
        out.push_back(std::move(p));
        cur.reset();
    };
    for (const auto& line : lines) {
        for (;;) {
            std::vector<const PaymentLine*> paid = cur ? cur->lines : std::vector<const PaymentLine*>{};
            paid.push_back(&line);
            auto o = build(paid, (cur ? cur->outputs.size() : 0) + 1 + extra);
            if (o && o->outputs.size() <= max_outputs && o->taken.size() <= max_inputs) {
                cur = std::move(o);
                break;
            }
            if (!cur) {  // alone in its transfer
                if (o) error = "one payment needs more than the limits of a transfer";
                return {};
            }
            close();  // does not fit: the line goes in a new transfer
        }
    }
    error.clear();
    if (cur) close();
    return out;
}

}  // namespace primechain::next
