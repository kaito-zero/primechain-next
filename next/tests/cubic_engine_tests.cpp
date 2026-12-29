// Cubic rings in the engine (degree-sheets.md, "Degree 3 in the engine"): opening a cubic ring by
// commit and reveal under parameter 99, mining it with version 2 ring works (cubicMineRow), the rows the
// ledger records (R12: e of each prime of norm q, P first in a P^2 Q row), refusals, and replay.
// Usage: primechain-next-cubic-engine-tests gate|mine
#include "primechain_next/crypto.hpp"
#include "primechain_next/engine.hpp"
#include "primechain_next/merkle.hpp"
#include "primechain_next/pratt.hpp"
#include "primechain_next/rings_cubic.hpp"

#include <filesystem>
#include <unistd.h>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

using namespace primechain::next;
namespace crypto = primechain::crypto;

namespace {

struct TestPolicy : Policy {
    TestPolicy() { min_fee_micro_units = 1; }
};
std::size_t checks = 0;
void require(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
std::uint64_t smallestFactor(std::uint64_t n) {
    for (std::uint64_t k = 2; k * k <= n; ++k)
        if (n % k == 0) return k;
    return n;
}
bool isPrime(std::uint64_t n) { return n >= 2 && smallestFactor(n) == n; }
std::uint64_t nextPrime(std::uint64_t n) {
    do ++n;
    while (!isPrime(n));
    return n;
}
std::uint32_t pid(Param p) { return static_cast<std::uint32_t>(p); }
std::uint64_t primeIndex(std::uint64_t q) {  // the main block of prime q: 2 is block 1
    std::uint64_t n = 0;
    for (std::uint64_t p = 2; p <= q; p = nextPrime(p)) ++n;
    return n;
}

struct Miner {
    crypto::SignatureKeyPair key;
    primechain::Address address;
};
Miner newMiner() {
    std::string error;
    auto key = crypto::generateProtocolSignatureKeyPair(error);
    require(key.has_value(), "key generation: " + error);
    return {*key, crypto::addressFromProtocolPublicKey(key->public_key)};
}
Bytes sign(const Miner& m, const Bytes& payload) {
    std::string error;
    auto s = crypto::signProtocolMessage(m.key.private_key, payload, error);
    require(s.has_value(), "signing: " + error);
    return *s;
}
Block closeNext(Engine& e, const Miner& ranger, const Miner& finder) {
    std::string error;
    const std::uint64_t f = e.chainFrontier().get_ui(), p = nextPrime(f);
    RangeSubmission r;
    r.network_id = e.policy().network_id;
    r.anchor = e.tip();
    r.start = f + 1;
    r.end = p - 1;
    for (auto n = f + 1; n < p; ++n) r.divisors.emplace_back(smallestFactor(n));
    r.provider = ranger.address;
    if (!e.hasKey(ranger.address)) r.public_key = ranger.key.public_key;
    r.signature = sign(ranger, rangeSigningPayload(r));
    require(e.submitRange(r, error), "range: " + error);
    while (e.decideNextRange()) {}
    PrimeSubmission s;
    s.network_id = e.policy().network_id;
    s.anchor = e.tip();
    s.prime = p;
    require(pratt::certify(s), "pratt certificate");
    s.provider = finder.address;
    if (!e.hasKey(finder.address)) s.public_key = finder.key.public_key;
    s.signature = sign(finder, primeSigningPayload(s));
    auto b = e.closeBlock(s, error);
    require(b.has_value(), "block: " + error);
    return *b;
}
Integer fundedAsset(const Engine& e, const Miner& m) {
    const Amount need = *Amount::fromRaw(e.parameter(Param::RingDeposit)).add(Amount::fromRaw(2 * e.parameter(Param::MinFee)));
    for (const auto& x : e.assets().assets())
        if (x.isMain() && !(e.balance(m.address, x.q) < need)) return x.q;
    throw std::runtime_error("no funded asset");
}

// Two certificates from experiments/degrees/cubic_vectors.txt (PARI): Q(zeta_7)+ and the field of
// discriminant -23. Both have Minkowski bounds below 2, so no generators.
CubicCertificate realCubic() {  // x^3 + x^2 - 2x - 1, D = 49
    CubicCertificate c;
    c.form = {1, 1, -2, -1};
    c.factors = {{Integer(7), 2}};
    c.units = {{0, -1, 0}, {-1, 1, 0}};
    return c;
}
CubicCertificate complexCubic() {  // D = -23
    CubicCertificate c;
    c.form = {1, 1, 2, 1};
    c.factors = {{Integer(23), 1}};
    c.units = {{-1, 1, -1}};
    return c;
}

Bytes salt(std::uint8_t tag) { return Bytes(kRingSaltBytes, tag); }

// Commit and reveal; returns the reveal's block.
std::uint64_t commitAndReveal(Engine& e, const Miner& founder, const Miner& closer, std::uint64_t type, const Bytes& cert,
                              std::uint8_t tag) {
    std::string error;
    RingCommit c;
    c.network_id = e.policy().network_id;
    c.discoverer = founder.address;
    c.commitment = ringCommitment(c.network_id, founder.address, salt(tag), certificateHash(type, kVersion1, cert));
    c.deposit_asset = fundedAsset(e, founder);
    c.deposit = Amount::fromRaw(e.parameter(Param::RingDeposit));
    c.nonce = e.nonce(founder.address) + 1;
    if (!e.hasKey(founder.address)) c.public_key = founder.key.public_key;
    c.signature = sign(founder, ringCommitSigningPayload(c));
    require(e.submitRingCommit(c, error), "commit: " + error);
    const Block b = closeNext(e, closer, closer);
    RingReveal v;
    v.commit_height = b.header.height;
    v.commit_index = b.ring_commits.size() - 1;
    v.salt = salt(tag);
    v.certificate_type = type;
    v.certificate = cert;
    require(e.submitRingReveal(v, error), "reveal: " + error);
    closeNext(e, closer, closer);
    return e.height();
}

Engine::RingBatchValue mineBatch(Engine& e) {
    std::string error;
    const auto v = e.buildRingBatch();
    require(v.has_value(), "a ring batch to propose");
    require(e.checkRingBatch(*v, error), "batch checks: " + error);
    require(e.applyDecidedRingBatch(*v, error), "batch applies: " + error);
    return *v;
}

// Segments (R7) of a cubic ring from main-chain prime `from`, as the miner client makes them.
std::vector<Segment> cubicSegments(const Engine& e, const CubicCertificate& cert, std::uint64_t from, std::size_t count) {
    std::vector<Segment> out;
    const std::uint64_t paid_limit = e.parameter(Param::SegmentPaidRows), inert_limit = e.parameter(Param::SegmentInertRows);
    const std::uint64_t F = e.chainFrontier().get_ui();
    std::uint64_t q = from;
    std::string error;
    while (out.size() < count) {
        Segment s;
        s.ring_id = cubicRingId(cert.form);
        s.start = q;
        std::uint64_t paid = 0, rows = 0;
        bool complete = false;
        for (; q <= F; q = nextPrime(q)) {
            CubicRowType t;
            std::vector<CubicElement> rec;
            require(cubicMineRow(cert, Integer(q), t, rec, error), "mine row: " + error);
            s.cubic_rows.push_back(t);
            for (auto& g : rec) s.cubic_generators.push_back(g);
            ++rows;
            if (t != CubicRowType::Inert) {
                if (++paid == paid_limit) { complete = true; break; }
            } else if (paid > 0 || rows == inert_limit) {
                complete = true;
                break;
            }
        }
        if (!complete) break;
        out.push_back(std::move(s));
        q = nextPrime(q);
    }
    return out;
}
RingWork cubicWork(const Engine& e, const Miner& m, const CubicCertificate& cert, std::vector<Segment> segs) {
    RingWork w;
    w.version = kRingRecordsCubic;
    w.network_id = e.policy().network_id;
    w.ring_id = cubicRingId(cert.form);
    w.miner = m.address;
    w.public_key = m.key.public_key;
    w.start = segs.front().start;
    w.segments = std::move(segs);
    w.signature = sign(m, ringWorkSigningPayload(w));
    return w;
}

// ---- gate: parameter 99 at 2 refuses a cubic reveal (the deposit is forfeited, nothing opens)
void gateTests() {
    const Miner A = newMiner(), B = newMiner();
    TestPolicy policy;
    Engine e(policy, Genesis{});
    require(e.parameter(Param::RingDegreeMax) == 2, "parameter 99 starts at 2");
    for (int k = 0; e.height() < 20; ++k) closeNext(e, k % 2 ? A : B, k % 2 ? B : A);
    commitAndReveal(e, A, B, kCubicCertificateType, encode(realCubic()), 1);
    require(e.rings().rings().empty(), "no cubic ring opens under parameter 99 = 2");
    bool forfeited = false;
    for (const auto& o : e.lastRingOutcomes())
        forfeited |= o.kind == RingOutcome::Kind::Forfeited && o.reason.find("parameter 99") != std::string::npos;
    require(forfeited, "the reveal is forfeited: cubic rings are not open (parameter 99)");
    std::cout << "gate: a cubic reveal under parameter 99 = 2 opens nothing; " << checks << " checks\n";
}

// ---- mine: open both rings, mine rows, check what the ledger records, refusals, replay
// `directory` empty: in memory. Otherwise a persistent chain there (rows go to the on-disk row
// index; testnet 9 stopped at its first cubic rows on 2026-12-29 because that index knew only
// quadratic shapes), reopened at the end from its state and again with the state rebuilt.
void mineTests(const std::string& directory = "") {
    std::string error;
    const Miner A = newMiner(), B = newMiner(), D = newMiner();
    TestPolicy policy;
    policy.parameters[pid(Param::RingDegreeMax)] = 3;
    std::optional<Engine> holder;
    if (directory.empty()) holder.emplace(policy, Genesis{});
    else holder = Engine::open(directory, policy, Genesis{}, error);
    require(holder.has_value(), "open the chain: " + error);
    Engine& e = *holder;
    for (int k = 0; e.height() < 40; ++k) closeNext(e, k % 2 ? A : B, k % 2 ? B : A);
    const CubicCertificate real = realCubic(), cplx = complexCubic();
    commitAndReveal(e, A, B, kCubicCertificateType, encode(real), 1);
    commitAndReveal(e, B, A, kCubicCertificateType, encode(cplx), 2);
    require(e.rings().rings().size() == 2, "two cubic rings open");
    const RingEntry* r1 = e.rings().byId(cubicRingId(real.form));
    const RingEntry* r2 = e.rings().byId(cubicRingId(cplx.form));
    require(r1 && r2 && r1->certificate_type == kCubicCertificateType && r1->cubic && r1->cubic->form == real.form &&
                r1->d == 49 && r1->founder == A.address && r2->d == -23 && r2->cubic->units == cplx.units,
            "the ring records hold the forms, discriminants and units");
    while (e.height() < 80) closeNext(e, A, B);

    // A version 1 (quadratic) work for a cubic ring is refused.
    {
        RingWork w = cubicWork(e, D, real, cubicSegments(e, real, 2, 1));
        w.version = kVersion1;
        w.signature = sign(D, ringWorkSigningPayload(w));
        require(!e.submitRingWork(w, error) && error.find("version") != std::string::npos, "a version 1 work for a cubic ring: " + error);
    }
    // A wrong generator is refused.
    {
        auto segs = cubicSegments(e, real, 2, 2);
        bool changed = false;
        for (auto& s : segs)
            if (!changed && !s.cubic_generators.empty()) { s.cubic_generators[0][0] += 1; changed = true; }
        require(changed, "a segment with a generator");
        require(!e.submitRingWork(cubicWork(e, D, real, segs), error), "a wrong generator refused: " + error);
    }
    // Valid works for both rings, mined in one batch.
    const auto segs1 = cubicSegments(e, real, 2, 4), segs2 = cubicSegments(e, cplx, 2, 4);
    require(!segs1.empty() && !segs2.empty(), "segments to mine");
    require(e.submitRingWork(cubicWork(e, D, real, segs1), error), "real cubic work: " + error);
    require(e.submitRingWork(cubicWork(e, D, cplx, segs2), error), "complex cubic work: " + error);
    const auto v = mineBatch(e);
    require(v.batch.blocks.size() == 2 && v.batch.blocks[0].version == kRingRecordsCubic, "two version 2 ring blocks");
    const Block mined = closeNext(e, A, B);
    (void)mined;

    // What the ledger recorded: per row, the primes of norm q with their e (R12), issuing e * v each.
    std::size_t rows = 0, primes = 0, backlogs = 0;
    std::map<CubicRowType, std::size_t> types;
    for (const auto& [ring, cert, segs] : {std::tuple{r1, &real, &segs1}, std::tuple{r2, &cplx, &segs2}}) {
        const Amount v_ = Amount::fromRaw(ring->terms.prime_value);
        for (const auto& s : *segs) {
            Integer q = s.start;
            for (std::size_t k = 0; k < s.cubic_rows.size(); ++k) {
                const CubicRowType t = s.cubic_rows[k];
                require(t == cubicRowType(cert->form, q), "row type at " + q.get_str());
                const auto row = e.assets().row(ring->number, q);
                require(row.has_value(), "row recorded at " + q.get_str());
                std::vector<std::uint32_t> es;
                for (const auto& p : row->primes) es.push_back(p.e);
                const std::vector<std::uint32_t> want = t == CubicRowType::Split       ? std::vector<std::uint32_t>{1, 1, 1}
                                                        : t == CubicRowType::Partial   ? std::vector<std::uint32_t>{1}
                                                        : t == CubicRowType::Ramified2 ? std::vector<std::uint32_t>{2, 1}
                                                        : t == CubicRowType::Ramified3 ? std::vector<std::uint32_t>{3}
                                                                                       : std::vector<std::uint32_t>{};
                require(es == want, "the e of row " + q.get_str());
                for (std::uint32_t i = 0; i < es.size(); ++i) {
                    const AssetId x{ring->number, q, i};
                    // A4: e * v, and the backlog share (parameter 19) when q's block came before the opening.
                    const Amount full = *v_.mul(es[i]);
                    const bool backlog = primeIndex(q.get_ui()) < ring->opened;
                    const Amount want_issued = backlog ? Amount::fromRaw(full.raw() * ring->terms.backlog_bp / 10000) : full;
                    require(e.assets().issued(x) == want_issued, "issued e * v (backlog share if mined before) at " + x.str());
                    backlogs += backlog;
                    require(e.assets().due(x, D.address) != Amount{}, "the miner is paid in " + x.str());
                    ++primes;
                }
                for (const auto& p : row->primes) require(p.below == std::vector<AssetId>{AssetId::main(q)}, "below: the main-chain prime");
                ++types[t];
                ++rows;
                q = nextPrime(q.get_ui());
            }
        }
    }
    require(types[CubicRowType::Ramified3] >= 1, "D = 49 has the P^3 row at 7");
    require(types[CubicRowType::Ramified2] >= 1, "D = -23 has the P^2 Q row at 23");
    require(types[CubicRowType::Split] >= 1 && types[CubicRowType::Partial] >= 1 && types[CubicRowType::Inert] >= 1, "every type seen");

    // Mine on past the opening: rows above primes mined after the ring opened issue the full e * v.
    std::size_t full_rows = 0;
    for (int round = 0; round < 200 && full_rows < 6; ++round) {
        for (const auto& [ring, cert] : {std::pair{r1, &real}, std::pair{r2, &cplx}}) {
            const std::uint64_t from = nextPrime(e.rings().ring(ring->number)->frontier.get_ui());
            auto more = cubicSegments(e, *cert, from, 4);
            if (!more.empty()) require(e.submitRingWork(cubicWork(e, D, *cert, more), error), "next work: " + error);
        }
        if (e.buildRingBatch()) mineBatch(e);
        closeNext(e, A, B);
        full_rows = 0;
        for (const auto& [ring, cert] : {std::pair{r1, &real}, std::pair{r2, &cplx}}) {
            const Amount v_ = Amount::fromRaw(ring->terms.prime_value);
            for (std::uint64_t q = 2; q <= e.rings().ring(ring->number)->frontier.get_ui(); q = nextPrime(q)) {
                if (primeIndex(q) < ring->opened) continue;
                const auto row = e.assets().row(ring->number, Integer(q));
                require(row.has_value(), "row after the opening at " + std::to_string(q));
                for (std::uint32_t i = 0; i < row->primes.size(); ++i)
                    require(e.assets().issued(AssetId{ring->number, Integer(q), i}) == *v_.mul(row->primes[i].e),
                            "full e * v after the opening at " + std::to_string(q));
                full_rows += !row->primes.empty();
            }
        }
    }
    require(full_rows >= 6, "paid rows above primes mined after the opening");

    // Replay from the blocks and ring batches gives the same state.
    const auto copy = Engine::replay(e.policy(), Genesis{}, e.blocks(), e.ringBatches(), error);
    require(copy.has_value(), "replay: " + error);
    require(merkleRoot(copy->rings().leaves()) == merkleRoot(e.rings().leaves()) && copy->assets().digest() == e.assets().digest(),
            "the replay has the same ring records and ledger");
    if (!directory.empty()) {  // the rows on disk: verified, and read back after a restart
        require(e.verifyState(error), "the persistent state verifies: " + error);
        const Hash256 assets = e.assets().digest(), rings = merkleRoot(e.rings().leaves());
        const std::uint64_t height = e.height();
        std::vector<std::pair<std::uint64_t, Integer>> keys;
        std::vector<Row> before;
        for (const RingEntry* ring : {r1, r2})
            for (std::uint64_t q = 2; q <= e.rings().ring(ring->number)->frontier.get_ui(); q = nextPrime(q)) {
                const auto row = e.assets().row(ring->number, Integer(q));
                require(row.has_value(), "a row on disk at " + std::to_string(q));
                keys.emplace_back(ring->number, Integer(q));
                before.push_back(*row);
            }
        holder.reset();
        for (const bool rebuild : {false, true}) {
            if (rebuild) std::filesystem::remove_all(std::filesystem::path(directory) / "state");
            auto again = Engine::open(directory, policy, Genesis{}, error);
            const std::string how = rebuild ? " (state rebuilt from the blocks)" : " (from the saved state)";
            require(again.has_value(), "reopen" + how + ": " + error);
            require(again->height() == height && again->assets().digest() == assets && merkleRoot(again->rings().leaves()) == rings,
                    "the reopened chain has the same height, ledger and rings" + how);
            for (std::size_t k = 0; k < keys.size(); ++k)
                require(again->assets().row(keys[k].first, keys[k].second) == before[k],
                        "row " + keys[k].second.get_str() + " of ring " + std::to_string(keys[k].first) + " read back" + how);
            require(again->verifyState(error), "the reopened state verifies" + how + ": " + error);
        }
        std::cout << "disk: " << keys.size() << " cubic rows stored, read back after a restart and after a rebuild\n";
    }
    std::cout << "mine: 2 cubic rings opened, " << rows << " rows (" << types[CubicRowType::Split] << " split, "
              << types[CubicRowType::Partial] << " partial, " << types[CubicRowType::Ramified2] << " P^2 Q, "
              << types[CubicRowType::Ramified3] << " P^3, " << types[CubicRowType::Inert] << " inert), " << primes
              << " new ring primes (" << backlogs << " at the backlog share), then " << full_rows
              << " paid rows after the opening at the full e * v; refusals and replay pass; " << checks << " checks\n";
}

}  // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    try {
        if (mode == "gate") gateTests();
        else if (mode == "mine") mineTests();
        else if (mode == "disk") {
            const auto dir = std::filesystem::temp_directory_path() / ("pcnext-cubic-disk-" + std::to_string(::getpid()));
            std::filesystem::remove_all(dir);
            mineTests(dir.string());
            std::filesystem::remove_all(dir);
        }
        else { std::cerr << "usage: primechain-next-cubic-engine-tests gate|mine\n"; return 64; }
    } catch (const std::exception& ex) {
        std::cout << "FAIL " << mode << ": " << ex.what() << " (after " << checks << " checks)\n";
        return 1;
    }
    std::cout << "PASS " << mode << "\n";
    return 0;
}
