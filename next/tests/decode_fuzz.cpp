// Coverage-guided fuzzing of the decoders that read bytes from the network or from block files
// (libFuzzer; build with -DPRIMECHAIN_FUZZ=ON and clang, see docs/fuzzing.md).
//
// The first input byte picks the target, the rest is the input. Besides "no crash, no sanitizer
// report", each target checks what the format promises:
//   - an accepted frame re-encodes to the same bytes (canonical encodings, as in wire_tests fuzz);
//   - an accepted model object re-encodes to the same bytes, for the objects with an encoder;
//   - the Pratt check never accepts a composite (checked against GMP's own test).
#include "primechain_next/consensus_messages.hpp"
#include "primechain_next/model.hpp"
#include "primechain_next/parameters.hpp"
#include "primechain_next/pratt.hpp"
#include "primechain_next/query.hpp"
#include "primechain_next/rings.hpp"
#include "primechain_next/wire.hpp"

#include <cstdint>
#include <cstdlib>
#include <cstdio>

using namespace primechain;
using namespace primechain::next;

namespace {

[[noreturn]] void fail(const char* what) {
    std::fprintf(stderr, "decode_fuzz: %s\n", what);
    std::abort();
}

const ParameterValues& params() {
    static const ParameterValues v = defaultParameters();
    return v;
}

const wire::Context& context(std::uint8_t side) {
    static const wire::Context link = wire::makeContext("primechain-next-wire-test", wire::kValidatorLink, params());
    static const wire::Context pub = wire::makeContext("primechain-next-wire-test", wire::kPublicPort, params());
    static const wire::Context files = wire::makeContext("primechain-next-wire-test", wire::kBlockFiles, params());
    static const wire::Context query = wire::makeContext("primechain-next-wire-test", wire::kLocalQuery, params());
    switch (side) {
    case wire::kValidatorLink: return link;
    case wire::kPublicPort: return pub;
    case wire::kBlockFiles: return files;
    default: return query;
    }
}

// The frame header carries a tag of the network ID; the seed corpus (decode_fuzz_seeds) starts
// the fuzzer from valid frames so it spends its time on the bodies.
void frame(std::uint8_t side, const Bytes& in) {
    const wire::Context& c = context(side);
    wire::Message m;
    std::string error;
    if (wire::decodeFrame(in, c, m, error) != wire::Refusal::None) return;
    Bytes again;
    if (!wire::encodeFrame(m, c, again, error)) fail("an accepted frame does not encode");
    if (again != in) fail("an accepted frame re-encodes to other bytes");
}

template <class T>
void model(const Bytes& in) {
    T x;
    std::string error;
    if (!decode(in, x, Limits{}, error)) return;
    if constexpr (requires { encode(x); }) {
        if (encode(x) != in) fail("an accepted object re-encodes to other bytes");
    }
}

void prime(const Bytes& in) {
    PrimeSubmission s;
    std::string error;
    if (!decode(in, s, Limits{}, error)) return;
    if (!checkPratt(s.prime, s.witness, s.factors, s.steps, error)) return;
    if (mpz_probab_prime_p(s.prime.get_mpz_t(), 40) == 0) fail("checkPratt accepted a composite");
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    if (size < 1) return 0;
    const std::uint8_t target = data[0] % 20;
    const Bytes in(data + 1, data + size);
    std::string error;
    switch (target) {
    case 0: frame(wire::kPublicPort, in); break;
    case 1: frame(wire::kBlockFiles, in); break;
    case 2: frame(wire::kValidatorLink, in); break;
    case 3: frame(wire::kLocalQuery, in); break;
    case 4: model<Block>(in); break;
    case 5: model<Transfer>(in); break;
    case 6: prime(in); break;
    case 7: model<RangeSubmission>(in); break;
    case 8: model<GovernanceTx>(in); break;
    case 9: model<NoteTx>(in); break;
    case 10: model<BankTx>(in); break;
    case 11: { consensus::Certificate c; (void)consensus::decode(in, c, Limits{}, error); break; }
    case 12: { consensus::Seal s; (void)consensus::decode(in, s, Limits{}, error); break; }
    case 13: { consensus::Value v; (void)consensus::decode(in, v, Limits{}, error); break; }
    case 14: { query::Answer a; (void)query::decodeAnswer(in, a, error); break; }
    case 15: {
        if (in.empty()) break;
        query::Request r;
        (void)query::decodeRequest(static_cast<wire::Type>(in[0]), Bytes(in.begin() + 1, in.end()), r, error);
        break;
    }
    case 16: { QuadCertificate q; (void)decode(in, q, CertificateLimits{}, error); break; }
    case 17: { RingBatch b; (void)decode(in, b, 256, error); break; }
    case 18: { RingWork w; (void)decode(in, w, 256, error); break; }
    case 19: { Segment s; (void)decode(in, s, SegmentLimits{}, 4096, error); break; }
    }
    return 0;
}
