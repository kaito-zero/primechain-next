// T1b: the JSON writers shared by the explorer and the gateway (json_out.hpp). Moved out of
// explorer.cpp unchanged; the explorer's output stays byte for byte the same.
#include "json_out.hpp"

#include "client.hpp"

#include "primechain_next/keys.hpp"
#include "primechain_next/parameters.hpp"
#include "primechain_next/merkle.hpp"
#include "primechain_next/wire.hpp"

#include <ctime>
#include <sstream>

namespace primechain::next::client {

std::string isoTime(std::uint64_t unix) {
    if (!unix) return "(no local time)";
    const std::time_t t = static_cast<std::time_t>(unix);
    std::tm tm{};
    gmtime_r(&t, &tm);
    char b[32];
    std::strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return b;
}

std::string js(const std::string& s) { return jsonString(s); }
std::string js(const Integer& n) { return "\"" + n.get_str() + "\""; }
std::string js(const Amount& a) { return "\"" + a.str() + "\""; }
std::string js(const Hash256& h) { return "\"" + hex(h) + "\""; }
std::string memoText(const Bytes& m) { return std::string(m.begin(), m.end()); }
// The memo as JSON fields: "memo" (text) when it is valid UTF-8, else "memo_hex".
std::string memoJson(const Bytes& m) {
    if (m.empty()) return "";
    const std::string t = memoText(m);
    return validUtf8(t) ? ",\"memo\":" + js(t) : ",\"memo_hex\":\"" + hex(m) + "\"";
}

std::string factorText(const std::vector<std::pair<Integer, std::uint64_t>>& fs) {
    std::string o;
    for (const auto& [q, e] : fs) {
        if (!o.empty()) o += " · ";
        o += q.get_str() + (e > 1 ? "^" + std::to_string(e) : "");
    }
    return o.empty() ? "1" : o;
}

std::string summaryJson(const query::BlockSummary& b) {
    std::ostringstream o;
    o << "{\"height\":" << b.height << ",\"hash\":" << js(b.hash) << ",\"local_time\":" << b.local_time << ",\"prime\":" << js(b.prime)
      << ",\"provider\":" << js(b.provider) << ",\"ranges\":" << b.ranges << ",\"transfers\":" << b.transfers
      << ",\"governance\":" << b.governance << ",\"ring_commits\":" << b.ring_commits << ",\"ring_payees\":" << b.ring_payees
      << ",\"ring_reveals\":" << b.ring_reveals;
    if (b.has_span) o << ",\"span\":[" << js(b.span_start) << "," << js(b.span_end) << "]";
    o << "}";
    return o.str();
}

const char* governanceName(const GovernanceTx& g) {
    return g.kind == GovernanceTxKind::Vote ? "vote" : g.kind == GovernanceTxKind::Ready ? "ready" : "double-vote";
}
// The proposal a vote or ready is for, or the hash of the validator key a double vote removes.
Hash256 governanceSubject(const GovernanceTx& g) {
    return g.kind == GovernanceTxKind::DoubleVote ? sha3(g.signer_key) : proposalId(g.proposal);
}

std::string transferJson(const Transfer& t) {
    std::ostringstream o;
    o << "{\"hash\":" << js(sha3(encode(t))) << ",\"sender\":" << js(t.sender) << ",\"nonce\":" << t.nonce << ",\"fee\":" << js(t.fee)
      << ",\"fee_asset\":" << js(t.fee_asset) << ",\"outputs\":[";
    for (std::size_t i = 0; i < t.outputs.size(); ++i)
        o << (i ? "," : "") << "{\"receiver\":" << js(t.outputs[i].receiver) << ",\"asset\":" << js(t.outputs[i].asset)
          << ",\"amount\":" << js(t.outputs[i].amount) << "}";
    o << "]";
    o << memoJson(t.memo) << "}";
    return o.str();
}

const char* noteKindText(NoteKind k) {
    return k == NoteKind::Issue ? "issue" : k == NoteKind::Endorse ? "endorse" : k == NoteKind::Pay ? "pay" : "claim";
}
const char* bankKindText(BankKind k) {
    return k == BankKind::Found ? "found" : k == BankKind::Redeem ? "redeem" : k == BankKind::Settle ? "settle" : k == BankKind::Reserve ? "reserve"
         : k == BankKind::Release ? "release" : k == BankKind::Rate ? "rate" : k == BankKind::Borrow ? "fed-borrow" : k == BankKind::Repay ? "fed-repay"
         : k == BankKind::FxTrade ? "fx-trade" : k == BankKind::FxFill ? "fx-fill" : k == BankKind::Service ? "service" : "fx-dispute";
}

const char* refusedSectionText(RefusedSection s) {
    return s == RefusedSection::Transfers ? "transfer" : s == RefusedSection::RingCommits ? "ring-commit" : s == RefusedSection::Notes ? "note" : "bank";
}

std::string blockJson(const query::BlockAnswer& a, const Block& b) {
    std::ostringstream o;
    std::string s = summaryJson(a.summary);
    s.pop_back();
    o << s;
    if (b.prime) o << ",\"witness\":" << js(b.prime->witness);
    o << ",\"range_list\":[";
    for (std::size_t i = 0; i < b.ranges.size(); ++i)
        o << (i ? "," : "") << "{\"provider\":" << js(b.ranges[i].provider) << ",\"start\":" << js(b.ranges[i].accepted_start)
          << ",\"end\":" << js(b.ranges[i].end) << "}";
    o << "],\"transfer_list\":[";
    for (std::size_t i = 0; i < b.transfers.size(); ++i) o << (i ? "," : "") << transferJson(b.transfers[i]);
    o << "],\"new_key_list\":[";
    for (std::size_t i = 0; i < b.new_keys.size(); ++i) o << (i ? "," : "") << js(b.new_keys[i].address);
    o << "],\"governance_list\":[";
    for (std::size_t i = 0; i < b.governance.size(); ++i)
        o << (i ? "," : "") << "{\"kind\":" << js(std::string(governanceName(b.governance[i])))
          << (b.governance[i].kind == GovernanceTxKind::DoubleVote ? ",\"key\":" : ",\"proposal\":") << js(governanceSubject(b.governance[i])) << "}";
    o << "],\"ring_commit_list\":[";
    for (std::size_t i = 0; i < b.ring_commits.size(); ++i)
        o << (i ? "," : "") << "{\"discoverer\":" << js(b.ring_commits[i].discoverer) << ",\"commitment\":" << js(b.ring_commits[i].commitment)
          << ",\"deposit_asset\":" << js(b.ring_commits[i].deposit_asset) << ",\"deposit\":" << js(b.ring_commits[i].deposit) << "}";
    o << "],\"ring_payee_list\":[";
    for (std::size_t i = 0; i < b.ring_payees.size(); ++i)
        o << (i ? "," : "") << "{\"ring\":" << b.ring_payees[i].ring << ",\"payee\":" << js(b.ring_payees[i].payee) << "}";
    o << "],\"note_list\":[";  // M2
    for (std::size_t i = 0; i < b.notes.size(); ++i) {
        const NoteTx& n = b.notes[i];
        Amount money;
        for (const auto& m : n.money) money = *money.add(m.amount);
        o << (i ? "," : "") << "{\"kind\":" << js(std::string(noteKindText(n.kind))) << ",\"note\":"
          << js(n.kind == NoteKind::Issue ? noteId(n) : n.note) << ",\"signer\":" << js(n.signer) << ",\"holder\":" << js(n.holder)
          << ",\"recourse\":" << (n.recourse ? "true" : "false") << ",\"money\":" << js(money) << ",\"payments\":[";
        for (std::size_t j = 0; j < n.schedule.size(); ++j)
            o << (j ? "," : "") << "{\"height\":" << n.schedule[j].height << ",\"amount\":" << js(n.schedule[j].amount) << "}";
        o << "]}";
    }
    o << "],\"bank_list\":[";  // M3
    for (std::size_t i = 0; i < b.banks.size(); ++i) {
        const BankTx& t = b.banks[i];
        Amount money;
        for (const auto& m : t.money) money = *money.add(m.amount);
        for (const auto& f : t.founders) money = *money.add(f.share);  // declared capital
        if (t.kind == BankKind::FxTrade && t.money.empty()) money = t.amount;  // a bank paying by amount (step 3)
        o << (i ? "," : "") << "{\"kind\":" << js(std::string(bankKindText(t.kind))) << ",\"bank\":"
          << js(t.kind == BankKind::Found ? bankId(t) : t.bank) << ",\"signer\":" << js(t.signer) << ",\"money\":" << js(money);
        if (t.kind == BankKind::Redeem) o << ",\"redemption\":" << js(redemptionId(t)) << ",\"amount\":" << js(t.amount) << ",\"payee\":" << js(t.payee);
        if (t.kind == BankKind::Settle) o << ",\"redemption\":" << js(t.redemption);
        o << "}";
    }
    o << "]";
    o << ",\"refused\":[";  // bank drill fix 1: (list, position) of what was included as refused
    for (std::size_t i = 0; i < b.refused.size(); ++i)
        o << (i ? "," : "") << "{\"list\":" << js(std::string(refusedSectionText(b.refused[i].section))) << ",\"position\":" << b.refused[i].position << "}";
    o << "]";
    // The ring batch applied before the block (its reveals and ring works): its size and hash here;
    // its items are certificate data, not listed.
    if (a.ring_batch) o << ",\"ring_batch\":{\"bytes\":" << a.ring_batch->size() << ",\"sha3\":" << js(sha3(*a.ring_batch)) << "}";
    o << "}";
    return o.str();
}


// ------------------------------------------------------------------ step 3: whole-answer writers

std::string u128Text(u128 v) {
    if (v == 0) return "0";
    std::string out;
    while (v) {
        out.insert(out.begin(), static_cast<char>('0' + static_cast<int>(v % 10)));
        v /= 10;
    }
    return out;
}

// New primes: on the main chain block rewards and the Fed tax; in each ring its awards (one unit of
// account with the main chain, rings design R11). Everything else moves primes that exist already.
SupplyTotals supplyTotals(const query::SupplyAnswer& a) {
    SupplyTotals t;
    for (const auto& l : a.lines) {
        const bool range_or_prime =
            l.kind == query::EventKind::RangeReward || l.kind == query::EventKind::PrimeReward;
        if (l.ring == 0 && range_or_prime) t.rewards = *t.rewards.add(l.total);
        if (l.ring == 0 && l.kind == query::EventKind::FedTax) t.fed_tax = *t.fed_tax.add(l.total);
        if (l.ring != 0 && l.kind == query::EventKind::RingAward)
            t.ring_issued[l.ring] = *t.ring_issued[l.ring].add(l.total);
    }
    t.issued = *t.rewards.add(t.fed_tax);
    for (const auto& [ring, amount] : t.ring_issued) t.rings_issued = *t.rings_issued.add(amount);
    for (const auto& r : a.rings) t.fed_rings = *t.fed_rings.add(r.fed_held);
    t.total = *t.issued.add(t.rings_issued);
    for (const auto& c : a.cash) t.cash_out = *t.cash_out.add(c.outstanding);
    return t;
}

const char* shapeName(std::size_t k) {
    static const char* names[] = {"", "inert", "split", "ramified", "split3", "partial3", "ramified21", "ramified3"};
    return k < sizeof names / sizeof *names ? names[k] : "";
}

std::string supplyJson(const query::SupplyAnswer& a) {
    SupplyTotals t = supplyTotals(a);
    std::ostringstream o;
    o << "{\"height\":" << a.height << ",\"issued\":" << js(t.total) << ",\"rings_issued\":" << js(t.rings_issued)
      << ",\"fed_fund_rings\":" << js(t.fed_rings) << ",\"main\":{\"issued\":" << js(t.issued)
      << ",\"block_rewards\":" << js(t.rewards) << ",\"fed_tax\":" << js(t.fed_tax)
      << ",\"fed_fund\":" << js(a.fed_fund) << ",\"fee_pool\":" << js(a.fee_pool)
      << ",\"cash_outstanding\":" << js(t.cash_out) << "},\"lines\":[";
    for (std::size_t i = 0; i < a.lines.size(); ++i) {
        const auto& l = a.lines[i];
        o << (i ? "," : "") << "{\"kind\":" << js(std::string(query::eventKindName(l.kind))) << ",\"cause\":"
          << js(std::string(moneyCauseName(l.cause))) << ",\"ring\":" << l.ring << ",\"total\":" << js(l.total)
          << ",\"count\":" << l.count << "}";
    }
    o << "],\"rings\":[";
    for (std::size_t i = 0; i < a.rings.size(); ++i) {
        const auto& r = a.rings[i];
        o << (i ? "," : "") << "{\"number\":" << r.number << ",\"degree\":" << r.degree << ",\"d\":\""
          << r.d.get_str() << "\",\"frontier\":\"" << r.frontier.get_str() << "\",\"issued\":"
          << js(t.ring_issued[r.number]) << ",\"fed_held\":" << js(r.fed_held) << ",\"rows\":{";
        bool first = true;
        for (std::size_t k = 1; k < r.shapes.size() && k < 8; ++k)
            if (r.shapes[k]) {
                o << (first ? "" : ",") << "\"" << shapeName(k) << "\":" << r.shapes[k];
                first = false;
            }
        o << "}}";
    }
    o << "],\"cash\":[";
    for (std::size_t i = 0; i < a.cash.size(); ++i) {
        const auto& c = a.cash[i];
        o << (i ? "," : "") << "{\"series\":" << c.series << ",\"denomination\":" << c.denomination
          << ",\"stamp\":" << (c.stamp ? "true" : "false") << ",\"outstanding\":" << js(c.outstanding)
          << ",\"spent\":" << c.spent << ",\"frozen\":" << (c.frozen ? "true" : "false")
          << ",\"closed\":" << (c.closed ? "true" : "false") << "}";
    }
    o << "]}";
    return o.str();
}

std::string withTip(const std::string& json, std::uint64_t height, const Hash256& tip) {
    const std::string head = "{\"height\":" + std::to_string(height);
    if (json.compare(0, head.size(), head) != 0) return json;
    return head + ",\"tip\":" + js(tip) + json.substr(head.size());
}

std::string pageJson(bool more, const std::string& next) {
    return more ? ",\"more\":true,\"next\":" + js(next) : std::string(",\"more\":false");
}

// An address's events, newest first. A prime is written flat (ring, asset, index), as in holdings.
std::string historyJson(const Address& address, const query::HistoryAnswer& a) {
    std::ostringstream o;
    o << "{\"height\":" << a.index_height << ",\"address\":" << js(address)
      << pageJson(a.more, std::to_string(a.next_before)) << ",\"events\":[";
    for (std::size_t i = 0; i < a.entries.size(); ++i) {
        const auto& e = a.entries[i];
        o << (i ? "," : "") << "{\"height\":" << e.event.height << ",\"kind\":"
          << js(std::string(query::eventKindName(e.event.kind))) << ",\"ring\":" << e.event.asset.ring
          << ",\"asset\":" << js(e.event.asset.q) << ",\"index\":" << e.event.asset.index
          << ",\"negative\":" << (e.event.negative ? "true" : "false") << ",\"amount\":" << js(e.event.amount)
          << ",\"balance\":" << js(e.balance);
        if (e.event.ref == query::RefKind::Item) o << ",\"item\":" << js(e.event.item);
        if (e.event.ref == query::RefKind::Range) o << ",\"range\":[" << js(e.event.start) << "," << js(e.event.end) << "]";
        if (e.event.ref == query::RefKind::Prime) o << ",\"prime\":" << js(e.event.end);
        o << memoJson(e.memo) << "}";
    }
    o << "]}";
    return o.str();
}

// The rings, by number. A ring's own state only: who founded it, who is paid now, how far its primes
// have been issued, and whatever lien, diversion or auction is on it. The balances behind a ring are
// an account question and are answered by /v1/account.
std::string ringsJson(const query::RingsAnswer& a) {
    std::ostringstream o;
    o << "{\"height\":" << a.height << ",\"open_commits\":" << a.open_commits
      << pageJson(a.more && !a.rings.empty(), a.rings.empty() ? "" : std::to_string(a.rings.back().number)) << ",\"rings\":[";
    for (std::size_t i = 0; i < a.rings.size(); ++i) {
        const auto& r = a.rings[i];
        o << (i ? "," : "") << "{\"number\":" << r.number << ",\"ring_id\":" << js(r.ring_id)
          << ",\"d\":" << js(r.d) << ",\"founder\":" << js(r.founder) << ",\"payee\":" << js(r.payee)
          << ",\"opened\":" << r.opened << ",\"frontier\":" << js(r.frontier)
          << ",\"paused\":" << (r.paused ? "true" : "false") << ",\"part2\":" << (r.part2 ? "true" : "false");
        if (r.lien_note != Hash256{})
            o << ",\"lien\":{\"note\":" << js(r.lien_note) << ",\"grace\":" << r.lien_grace
              << ",\"owner\":" << js(r.lien_owner) << "}";
        if (r.diverted_note != Hash256{})
            o << ",\"diverted\":{\"note\":" << js(r.diverted_note) << ",\"owner\":" << js(r.diverted_owner) << "}";
        if (r.auction_end)
            o << ",\"auction\":{\"ends\":" << r.auction_end << ",\"best\":" << js(r.auction_best)
              << ",\"amount\":" << js(r.auction_amount) << "}";
        o << "}";
    }
    o << "]}";
    return o.str();
}

// Every parameter with the value in force and its whole history, and the proposals the chain knows
// about. Deliberately not the explorer's governance page: that also decodes every vote on chain to
// show who voted for what, which needs the validator set and is a page rather than a wallet fact.
std::string parametersJson(const query::GovernanceAnswer& a) {
    std::ostringstream o;
    o << "{\"height\":" << a.height << ",\"votes_truncated\":" << (a.votes_truncated ? "true" : "false")
      << ",\"params\":[";
    for (std::size_t i = 0; i < a.params.size(); ++i) {
        const auto& p = a.params[i];
        const auto* spec = findParam(p.id);
        o << (i ? "," : "") << "{\"id\":" << p.id << ",\"name\":" << js(std::string(spec ? spec->name : "?"))
          << ",\"value\":\"" << (p.history.empty() ? "" : u128Text(p.history.back().second))
          << "\",\"since\":" << (p.history.empty() ? 0 : p.history.back().first) << ",\"history\":[";
        for (std::size_t k = 0; k < p.history.size(); ++k)
            o << (k ? "," : "") << "[" << p.history[k].first << ",\"" << u128Text(p.history[k].second) << "\"]";
        o << "]}";
    }
    o << "],\"proposals\":[";
    for (std::size_t i = 0; i < a.proposals.size(); ++i) {
        const auto& p = a.proposals[i];
        o << (i ? "," : "") << "{\"id\":" << js(p.id) << ",\"kind\":" << static_cast<unsigned>(p.kind)
          << ",\"effective\":" << p.effective_height << ",\"expiry\":" << p.expiry_height
          << ",\"votes\":" << p.votes << ",\"quorum\":" << p.quorum
          << ",\"scheduled\":" << (p.scheduled ? "true" : "false") << "}";
    }
    o << "]}";
    return o.str();
}


// One note. Taken from the explorer's `note ID`, field for field and in the same order, so that
// command's output does not change; the gateway's list writes the same object per note.
std::string noteJson(const Hash256& id, const Note& n, bool account_lien, std::uint64_t height) {
    const auto total = noteTotal(n.schedule);
    const Amount overdue = noteOverdueAmount(n, height);
    std::ostringstream o;
    o << "{\"id\":" << js(id) << ",\"height\":" << height << ",\"issuer\":" << js(n.issuer)
      << ",\"holder\":" << js(n.holder) << ",\"issued\":" << n.issued
      << ",\"total\":" << js(total ? *total : Amount{}) << ",\"paid\":" << js(n.paid)
      << ",\"overdue\":" << js(overdue) << ",\"account_lien\":" << (account_lien ? "true" : "false")
      << ",\"payments\":[";
    for (std::size_t j = 0; j < n.schedule.size(); ++j)
        o << (j ? "," : "") << "{\"height\":" << n.schedule[j].height << ",\"amount\":" << js(n.schedule[j].amount) << "}";
    o << "],\"recourse\":[";
    for (std::size_t j = 0; j < n.recourse.size(); ++j) o << (j ? "," : "") << js(n.recourse[j]);
    o << "]}";
    return o.str();
}

// An address's open notes. The outstanding figure is given as well as paid and total: a wallet screen
// wants "what is still owed" without doing the subtraction itself, and noteOutstanding is the engine's
// own answer to that rather than a second opinion.
std::string notesJson(const query::NotesAnswer& a) {
    std::ostringstream o;
    o << "{\"height\":" << a.height << pageJson(a.more && !a.notes.empty(), a.notes.empty() ? "" : hex(a.notes.back().id)) << ",\"notes\":[";
    for (std::size_t i = 0; i < a.notes.size(); ++i) {
        const auto& e = a.notes[i];
        std::string one = noteJson(e.id, e.note, e.account_lien, a.height);
        // Add what a wallet would otherwise compute: what is left to pay, and when the next payment is.
        const Amount outstanding = noteOutstanding(e.note);
        const auto next = noteNextPayment(e.note);
        std::ostringstream extra;
        extra << ",\"outstanding\":" << js(outstanding) << ",\"overdue_now\":"
              << (noteOverdue(e.note, a.height) ? "true" : "false");
        if (next) extra << ",\"next_payment\":{\"height\":" << next->height << ",\"amount\":" << js(next->amount) << "}";
        one.insert(one.size() - 1, extra.str());  // before the closing brace
        o << (i ? "," : "") << one;
    }
    o << "]}";
    return o.str();
}

// The banks. Without `full`, only the customer's view (docs/reference-bank.md, "Where the customer side
// lives"): which banks exist, whether they are open for business, how to reach the desk, the terms, and
// the asking address's own position. The operator console reads its own follower's index and needs
// none of this, so the default answer is not shaped for it.
std::string banksJson(const query::BanksAnswer& a, bool personal, bool full) {
    std::ostringstream o;
    // The answer's one `more` covers two lists. The cursor pages the banks, so it is offered only when the
    // page of banks is full; a cut list of redemptions is said on its own, or a client would page for ever.
    const bool more_banks = a.more && a.banks.size() >= query::kDefaultPage;
    o << "{\"height\":" << a.height << pageJson(more_banks, more_banks ? hex(a.banks.back().id) : "");
    if (full) o << ",\"discount_rate\":" << a.discount_rate << ",\"interbank_rate\":" << a.interbank_rate;
    o << ",\"banks\":[";
    for (std::size_t i = 0; i < a.banks.size(); ++i) {
        const auto& b = a.banks[i];
        o << (i ? "," : "") << "{\"id\":" << js(b.id) << ",\"name\":" << js(b.name)
          << ",\"registered\":" << b.registered << ",\"active\":" << (b.active ? "true" : "false")
          << ",\"frozen\":" << (b.frozen ? "true" : "false")
          // A customer must be told this: below rho with nothing to fill it means no new deposits.
          << ",\"reserve_short\":" << (b.reserve_short ? "true" : "false")
          << ",\"rate\":" << b.rate;
        if (b.next_rate_at) o << ",\"next_rate\":" << b.next_rate << ",\"next_rate_at\":" << b.next_rate_at;
        if (!b.endpoint.empty()) o << ",\"endpoint\":" << js(b.endpoint) << ",\"service_key\":" << js(hex(b.service_key));
        // Paying one of these is how a customer opens an account and deposits.
        o << ",\"deposit_addresses\":[";
        bool first = true;
        for (const auto& r : b.roles)
            if (r.role == BankRole::Deposit) {
                o << (first ? "" : ",") << js(r.address);
                first = false;
            }
        o << "]";
        if (personal) o << ",\"deposit\":" << js(b.deposit);
        if (full) {
            o << ",\"reserve\":" << js(b.reserve) << ",\"deposits\":" << js(b.deposits)
              << ",\"customers\":" << b.customers << ",\"frozen_at\":" << b.frozen_at
              << ",\"fed_shares\":" << js(b.fed_shares) << ",\"fx_disputes\":" << b.fx_disputes
              << ",\"fx_claims\":" << b.fx_claims << ",\"owners\":[";
            for (std::size_t k = 0; k < b.owners.size(); ++k)
                o << (k ? "," : "") << "{\"address\":" << js(b.owners[k].first) << ",\"shares\":" << js(b.owners[k].second) << "}";
            o << "],\"roles\":[";
            for (std::size_t k = 0; k < b.roles.size(); ++k)
                o << (k ? "," : "") << "{\"role\":" << js(std::string(b.roles[k].role == BankRole::Deposit ? "deposit" : "operations"))
                  << ",\"address\":" << js(b.roles[k].address) << "}";
            o << "],\"fx\":[";
            for (std::size_t k = 0; k < b.fx.size(); ++k)
                o << (k ? "," : "") << "{\"currency\":" << b.fx[k].first << ",\"bought\":" << js(b.fx[k].second.bought)
                  << ",\"sold\":" << js(b.fx[k].second.sold) << "}";
            o << "]";
        }
        o << "}";
    }
    o << "]";
    // Without an address the node lists every customer's redemptions: on chain and public, but not what
    // somebody looking for a bank asked for, so only the full answer carries those.
    if (personal || full) {
        o << ",\"redemptions\":[";
        for (std::size_t i = 0; i < a.redemptions.size(); ++i) {
            const auto& [id, r] = a.redemptions[i];
            o << (i ? "," : "") << "{\"id\":" << js(id) << ",\"bank\":" << js(r.bank) << ",\"customer\":" << js(r.customer)
              << ",\"payee\":" << js(r.payee) << ",\"amount\":" << js(r.amount) << ",\"due\":" << r.due
              << ",\"overdue\":" << (r.due <= a.height ? "true" : "false") << "}";
        }
        o << "],\"redemptions_more\":"
          << (a.more && a.redemptions.size() >= query::kDefaultPage ? "true" : "false");
    }
    if (full) {
        o << ",\"loans\":[";
        for (std::size_t i = 0; i < a.loans.size(); ++i) {
            const auto& [id, l] = a.loans[i];
            o << (i ? "," : "") << "{\"id\":" << js(id) << ",\"bank\":" << js(l.bank) << ",\"borrower\":" << js(l.borrower)
              << ",\"principal\":" << js(l.principal) << ",\"interest\":" << js(l.interest) << ",\"rate\":" << l.rate
              << ",\"since\":" << l.since << ",\"due\":" << l.due << "}";
        }
        o << "]";
    }
    o << "}";
    return o.str();
}

}  // namespace primechain::next::client
