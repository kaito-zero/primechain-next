// The phone core, behind the C boundary of pcnext_mobile.h. Every function is a thin cover over
// the same keys.hpp the desktop wallet uses, so a phone and a laptop restored from the same 24
// words arrive at the same address by construction, not by agreement.
#include "pcnext_mobile.h"

#include <cstring>
#include <sstream>
#include <string>
#include <vector>

#include "primechain_next/keys.hpp"

using primechain::next::Seed;

namespace {

// Per thread, so two screens failing at once cannot overwrite each other's reason.
thread_local std::string g_error;

int fail(int code, const std::string& why) {
    g_error = why;
    return code;
}

int ok() {
    g_error.clear();
    return PCNEXT_OK;
}

// Writes s into out, or says the buffer is too small and writes nothing.
int put(const std::string& s, char* out, size_t cap) {
    if (out == nullptr) return fail(PCNEXT_ERR_ARG, "no buffer given");
    if (s.size() + 1 > cap)
        return fail(PCNEXT_ERR_ARG, "the buffer holds " + std::to_string(cap) + " bytes, the answer needs " +
                                        std::to_string(s.size() + 1));
    std::memcpy(out, s.data(), s.size());
    out[s.size()] = '\0';
    return ok();
}

bool readSeed(const uint8_t* seed, Seed& out) {
    if (seed == nullptr) return false;
    std::memcpy(out.data(), seed, out.size());
    return true;
}

}  // namespace

extern "C" {

int pcnext_abi_version(void) { return PCNEXT_ABI_VERSION; }

const char* pcnext_build(void) {
#ifdef PRIMECHAIN_NEXT_BUILD
    return PRIMECHAIN_NEXT_BUILD;
#else
    return "unknown";
#endif
}

const char* pcnext_last_error(void) { return g_error.c_str(); }

int pcnext_seed_new(uint8_t* seed) {
    if (seed == nullptr) return fail(PCNEXT_ERR_ARG, "no buffer given");
    Seed s{};
    if (!primechain::next::randomSeed(s)) return fail(PCNEXT_ERR_RANDOM, "the system gave no randomness");
    std::memcpy(seed, s.data(), s.size());
    pcnext_wipe(s.data(), s.size());
    return ok();
}

int pcnext_seed_to_words(const uint8_t* seed, char* out, size_t cap) {
    Seed s{};
    if (!readSeed(seed, s)) return fail(PCNEXT_ERR_ARG, "no seed given");
    const std::vector<std::string> words = primechain::next::seedToWords(s);
    pcnext_wipe(s.data(), s.size());
    std::string joined;
    for (const std::string& w : words) {
        if (!joined.empty()) joined += ' ';
        joined += w;
    }
    return put(joined, out, cap);
}

int pcnext_words_to_seed(const char* words, uint8_t* seed) {
    if (words == nullptr) return fail(PCNEXT_ERR_ARG, "no words given");
    if (seed == nullptr) return fail(PCNEXT_ERR_ARG, "no buffer given");
    // Any run of blank space separates, and case is ignored, so a restore screen can pass on
    // exactly what was typed: a stray double space or a capital first letter is not an error
    // worth making somebody retype 24 words for.
    std::vector<std::string> list;
    std::istringstream in(words);
    std::string w;
    while (in >> w) {
        for (char& c : w)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        list.push_back(w);
    }
    Seed s{};
    std::string error;
    if (!primechain::next::wordsToSeed(list, s, error)) {
        pcnext_wipe(s.data(), s.size());
        return fail(PCNEXT_ERR_WORDS, error);
    }
    std::memcpy(seed, s.data(), s.size());
    pcnext_wipe(s.data(), s.size());
    return ok();
}

int pcnext_address_from_seed(const uint8_t* seed, char* out, size_t cap) {
    Seed s{};
    if (!readSeed(seed, s)) return fail(PCNEXT_ERR_ARG, "no seed given");
    std::string error;
    const auto key = primechain::next::hybridKeyFromSeed(s, error);
    pcnext_wipe(s.data(), s.size());
    if (!key) return fail(PCNEXT_ERR_KEY, error.empty() ? "the seed yielded no key" : error);
    const std::string address = primechain::next::addressOfKey(key->public_key);
    return put(address, out, cap);
}

int pcnext_address_check(const char* address) {
    if (address == nullptr) return fail(PCNEXT_ERR_ARG, "no address given");
    if (!primechain::next::isUserAddress(address)) return fail(PCNEXT_ERR_ADDRESS, "not an address of this chain");
    return ok();
}

void pcnext_wipe(void* p, size_t n) {
    if (p == nullptr || n == 0) return;
    // Through a volatile pointer, so it is not optimised away as a dead store.
    volatile unsigned char* q = static_cast<volatile unsigned char*>(p);
    while (n-- > 0) *q++ = 0;
}

}  // extern "C"
