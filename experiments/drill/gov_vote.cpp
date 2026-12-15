// Drill tool (testnet only, 2026-12-15): one validator's vote on a parameter change, signed with the
// local consensus key and submitted on the public port. A stand-in until T2 brings the governance CLI.
// Usage: gov_vote --key consensus.key --network ID --connect HOST:PORT --param ID --old V --new V
//                 --effective H --expiry H --sequence S --digest HEX
#include "client.hpp"
#include "primechain_next/crypto.hpp"
#include "primechain_next/keyfile.hpp"
#include "primechain_next/model.hpp"
#include <iostream>
#include <map>

using namespace primechain::next;
using namespace primechain::next::client;

int main(int argc, char** argv) {
    std::map<std::string, std::string> a;
    for (int i = 1; i + 1 < argc; i += 2) a[std::string(argv[i]).substr(2)] = argv[i + 1];
    for (const char* k : {"key", "network", "connect", "param", "old", "new", "effective", "expiry", "sequence", "digest"})
        if (!a.count(k)) { std::cerr << "gov_vote: needs --" << k << "\n"; return 64; }
    std::string error;
    KeyPair key;
    if (!readKeyFile(a["key"], key, error)) { std::cerr << "gov_vote: " << error << "\n"; return 1; }
    GovernanceProposal p;
    p.network_id = a["network"];
    p.kind = GovernanceKind::ParamChange;
    p.changes.push_back({static_cast<std::uint32_t>(std::stoul(a["param"])), static_cast<u128>(std::stoull(a["old"])),
                         static_cast<u128>(std::stoull(a["new"]))});
    p.effective_height = std::stoull(a["effective"]);
    p.expiry_height = std::stoull(a["expiry"]);
    p.sequence = std::stoull(a["sequence"]);
    Bytes digest;
    if (!unhex(a["digest"], digest) || digest.size() != p.validator_set_digest.size()) { std::cerr << "gov_vote: bad --digest\n"; return 64; }
    std::copy(digest.begin(), digest.end(), p.validator_set_digest.begin());
    GovernanceTx t;
    t.kind = GovernanceTxKind::Vote;
    t.proposal = p;
    t.signer_key = key.public_key;
    auto sig = primechain::crypto::signProtocolMessage(key.secret_key, governanceSigningPayload(t), error);
    if (!sig) { std::cerr << "gov_vote: " << error << "\n"; return 1; }
    t.signature = *sig;
    Endpoint e;
    if (!parseEndpoint(a["connect"], e, error)) { std::cerr << "gov_vote: " << error << "\n"; return 64; }
    Connection conn(a["network"]);
    if (!conn.open(e, "", 5, error)) { std::cerr << "gov_vote: " << error << "\n"; return 2; }
    const auto r = conn.submit(t, 10, error);
    if (!r) { std::cerr << "gov_vote: " << error << "\n"; return 2; }
    std::cout << "vote on proposal " << hex(proposalId(p)) << ": " << resultName(r->code) << (r->reason.empty() ? "" : " (" + r->reason + ")") << "\n";
    return r->code == wire::ResultCode::Accepted ? 0 : 1;
}
