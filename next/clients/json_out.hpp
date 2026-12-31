#pragma once
// T1b: the JSON writers shared by the reference explorer and the wallet gateway.
//
// One place, so that two programs cannot drift in how a block, a transfer or a note is written out.
// They were the explorer's own; the gateway (docs/wallet-gateway.md) serves the same JSON over HTTP,
// so they moved here unchanged rather than being written a second time.
#include "primechain_next/model.hpp"
#include "primechain_next/query.hpp"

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

}  // namespace primechain::next::client
