#pragma once
// T1b: the JSON writers shared by the reference explorer and the wallet gateway.
//
// One place, so that two programs cannot drift in how a block, a transfer or a note is written out.
// They were the explorer's own; the gateway (docs/wallet-gateway.md) serves the same JSON over HTTP,
// so they moved here unchanged rather than being written a second time.
#include "primechain_next/model.hpp"
#include "primechain_next/notes.hpp"
#include "primechain_next/query.hpp"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace primechain::next::client {

std::string isoTime(std::uint64_t unix);  // "(no local time)" for 0

std::string js(const std::string& s);
std::string js(const Integer& n);
std::string js(const Amount& a);
std::string js(const Hash256& h);
std::string memoText(const Bytes& m);
std::string memoJson(const Bytes& m);  // ",\"memo\":..." or ",\"memo_hex\":..."; empty for no memo
std::string factorText(const std::vector<std::pair<Integer, std::uint64_t>>& fs);

std::string summaryJson(const query::BlockSummary& b);
const char* governanceName(const GovernanceTx& g);
Hash256 governanceSubject(const GovernanceTx& g);
std::string transferJson(const Transfer& t);
const char* noteKindText(NoteKind k);
const char* bankKindText(BankKind k);
const char* refusedSectionText(RefusedSection s);
std::string blockJson(const query::BlockAnswer& a, const Block& b);

std::string u128Text(u128 v);  // a parameter value in decimal; u128 has no stream operator
const char* shapeName(std::size_t k);  // a ring row's shape by RowIndex::Shape (1..7); "" otherwise

// Step 3 of the gateway (docs/wallet-gateway.md). The supply answer's aggregates live here rather
// than in either caller: the explorer prints them as text, the gateway serves them as JSON, and the
// arithmetic -- what counts as newly issued, what merely moved -- must not differ between the two.
struct SupplyTotals {
    Amount issued;        // main chain, newly issued: block rewards plus the Fed tax
    Amount rewards;       // block rewards alone
    Amount fed_tax;
    Amount rings_issued;  // every ring's awards together
    Amount fed_rings;     // ring primes the Fed fund holds
    Amount total;         // issued + rings_issued
    Amount cash_out;      // value in cash kinds' vaults, not yet redeemed
    std::map<std::uint64_t, Amount> ring_issued;  // by ring number
};
SupplyTotals supplyTotals(const query::SupplyAnswer& a);

// Puts the block hash next to the height an answer starts with: {"height":N,"tip":"...",... The query
// answers below carry a height only, and the gateway promises both (docs/wallet-gateway.md).
std::string withTip(const std::string& json, std::uint64_t height, const Hash256& tip);

// Paging is written one way everywhere: "more", and when it is true "next", a string the client sends
// back unchanged as the route's cursor.
std::string pageJson(bool more, const std::string& next);  // ",\"more\":..." and perhaps ",\"next\":..."

// Whole-answer writers, no trailing newline (the caller adds one), as with summaryJson and blockJson.
std::string historyJson(const Address& address, const query::HistoryAnswer& a);
std::string supplyJson(const query::SupplyAnswer& a);
std::string ringsJson(const query::RingsAnswer& a);
std::string parametersJson(const query::GovernanceAnswer& a);

// One note, as the explorer's `note ID` writes it. `height` is the chain height the overdue figure was
// computed against, and travels with the note: an overdue amount without the height it was judged at
// says nothing.
std::string noteJson(const Hash256& id, const Note& n, bool account_lien, std::uint64_t height);
std::string notesJson(const query::NotesAnswer& a);

// The banks. `full` writes everything a bank record holds -- owners, role keys, Fed loans, FX
// positions, dispute counts; otherwise only what a customer needs to find a bank and deal with it.
// `personal`: the request named an address, so the deposits and redemptions in the answer are its own.
std::string banksJson(const query::BanksAnswer& a, bool personal, bool full);

}  // namespace primechain::next::client
