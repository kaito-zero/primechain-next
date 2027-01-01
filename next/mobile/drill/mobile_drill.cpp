// A stand-in for the app, so the phone core can be proved against a live chain before any Kotlin
// exists (docs/phone-app.md). It does only what Kotlin will do: hold a seed, take the holdings the
// gateway gave, ask the core to plan or to sign, and print the result. The network is left to the
// shell around it, exactly as the core leaves it to the app.
//
//   mobile_drill address   SEEDFILE
//   mobile_drill new       SEEDFILE
//   mobile_drill plan      HOLDINGS TO AMOUNT FEE NONCE
//   mobile_drill sign      SEEDFILE HOLDINGS TO AMOUNT FEE NONCE REGISTERED [MEMO]
//
// HOLDINGS is one holding a line: "ring prime index amount", the amounts in the smallest unit, as
// the gateway's holdings page gives them.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "pcnext_mobile.h"

namespace {

int fail(const std::string& what) {
    std::fprintf(stderr, "%s: %s\n", what.c_str(), pcnext_last_error());
    return 1;
}

bool readSeedFile(const char* path, std::uint8_t* seed) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::string hex((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    while (!hex.empty() && (hex.back() == '\n' || hex.back() == '\r' || hex.back() == ' ')) hex.pop_back();
    if (hex.size() != PCNEXT_SEED_BYTES * 2) return false;
    for (int i = 0; i < PCNEXT_SEED_BYTES; ++i) seed[i] = static_cast<std::uint8_t>(std::stoul(hex.substr(i * 2, 2), nullptr, 16));
    return true;
}

struct Held {
    std::string asset, amount;
    std::uint64_t ring{0};
    std::uint32_t index{0};
};

bool readHoldingsFile(const char* path, std::vector<Held>& out) {
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream s(line);
        Held h;
        if (!(s >> h.ring >> h.asset >> h.index >> h.amount)) return false;
        out.push_back(h);
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: mobile_drill new|address|plan|sign ...\n");
        return 2;
    }
    const std::string what = argv[1];
    std::uint8_t seed[PCNEXT_SEED_BYTES]{};

    if (what == "new") {
        if (pcnext_seed_new(seed) != PCNEXT_OK) return fail("new");
        char words[PCNEXT_WORDS_CAP];
        if (pcnext_seed_to_words(seed, words, sizeof words) != PCNEXT_OK) return fail("words");
        std::ofstream out(argv[2], std::ios::binary | std::ios::trunc);
        char hex[PCNEXT_SEED_BYTES * 2 + 1];
        for (int i = 0; i < PCNEXT_SEED_BYTES; ++i) std::snprintf(hex + i * 2, 3, "%02x", seed[i]);
        out << hex << "\n";
        out.close();
        char address[PCNEXT_ADDRESS_CAP];
        if (pcnext_address_from_seed(seed, address, sizeof address) != PCNEXT_OK) return fail("address");
        // The words are written nowhere: this is a drill wallet, and the seed file is the backup.
        std::printf("%s\n", address);
        pcnext_wipe(words, sizeof words);
        pcnext_wipe(seed, sizeof seed);
        pcnext_wipe(hex, sizeof hex);
        return 0;
    }

    if (what == "address") {
        if (!readSeedFile(argv[2], seed)) { std::fprintf(stderr, "address: cannot read the seed\n"); return 1; }
        char address[PCNEXT_ADDRESS_CAP];
        const int r = pcnext_address_from_seed(seed, address, sizeof address);
        pcnext_wipe(seed, sizeof seed);
        if (r != PCNEXT_OK) return fail("address");
        std::printf("%s\n", address);
        return 0;
    }

    if (what == "plan" && argc >= 7) {
        std::vector<Held> held;
        if (!readHoldingsFile(argv[2], held)) { std::fprintf(stderr, "plan: cannot read the holdings\n"); return 1; }
        std::vector<pcnext_holding> h;
        for (const Held& x : held) h.push_back(pcnext_holding{x.ring, x.asset.c_str(), x.index, x.amount.c_str()});
        char out[1 << 16];
        if (pcnext_plan_payment(h.data(), h.size(), argv[3], argv[4], argv[5],
                                std::strtoull(argv[6], nullptr, 10), out, sizeof out) != PCNEXT_OK)
            return fail("plan");
        std::printf("%s\n", out);
        return 0;
    }

    if (what == "sign" && argc >= 9) {
        if (!readSeedFile(argv[2], seed)) { std::fprintf(stderr, "sign: cannot read the seed\n"); return 1; }
        std::vector<Held> held;
        if (!readHoldingsFile(argv[3], held)) { std::fprintf(stderr, "sign: cannot read the holdings\n"); return 1; }
        std::vector<pcnext_holding> h;
        for (const Held& x : held) h.push_back(pcnext_holding{x.ring, x.asset.c_str(), x.index, x.amount.c_str()});
        std::vector<std::uint8_t> frame(1 << 20);
        std::size_t len = 0;
        const char* memo = argc > 9 ? argv[9] : nullptr;
        const int r = pcnext_sign_payment(seed, "pcnext-testnet-9", h.data(), h.size(), argv[4], argv[5], argv[6],
                                          std::strtoull(argv[7], nullptr, 10), std::atoi(argv[8]), memo, frame.data(),
                                          frame.size(), &len);
        pcnext_wipe(seed, sizeof seed);
        if (r != PCNEXT_OK) return fail("sign");
        for (std::size_t i = 0; i < len; ++i) std::printf("%02x", frame[i]);
        std::printf("\n");
        std::fprintf(stderr, "%zu bytes\n", len);
        return 0;
    }

    std::fprintf(stderr, "mobile_drill: wrong arguments\n");
    return 2;
}
