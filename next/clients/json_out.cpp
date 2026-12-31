// T1b: the JSON writers shared by the explorer and the gateway (json_out.hpp). Moved out of
// explorer.cpp unchanged; the explorer's output stays byte for byte the same.
#include "json_out.hpp"

#include "client.hpp"

#include "primechain_next/keys.hpp"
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

}  // namespace primechain::next::client
