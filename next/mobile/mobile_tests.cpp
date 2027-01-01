// The phone core's tests (docs/phone-app.md). These run on the machine that builds them, x86 or
// aarch64 under emulation, and they are what must pass on a device before any screen exists.
//
// The property worth proving is not that the functions return something. It is that a phone and a
// laptop restored from the same 24 words arrive at the same address, that words survive whatever a
// person types, and that no buffer is ever overrun.
#include "pcnext_mobile.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "primechain_next/keys.hpp"

namespace {

int checks = 0;
int failures = 0;

void check(bool ok, const std::string& what) {
    ++checks;
    if (ok) return;
    ++failures;
    std::printf("  FAIL: %s\n", what.c_str());
    const char* why = pcnext_last_error();
    if (why != nullptr && *why != '\0') std::printf("        last error: %s\n", why);
}

std::string addressOf(const std::uint8_t* seed) {
    char buf[PCNEXT_ADDRESS_CAP];
    if (pcnext_address_from_seed(seed, buf, sizeof buf) != PCNEXT_OK) return {};
    return buf;
}

}  // namespace

int main() {
    std::printf("mobile core tests\n");

    check(pcnext_abi_version() == PCNEXT_ABI_VERSION, "the ABI version is the one the header declares");
    check(pcnext_build() != nullptr && *pcnext_build() != '\0', "the build is named");
    check(pcnext_last_error() != nullptr, "the error string is never null");

    // A new wallet, and the words of it.
    std::uint8_t seed[PCNEXT_SEED_BYTES]{};
    check(pcnext_seed_new(seed) == PCNEXT_OK, "a new seed is made");
    bool all_zero = true;
    for (unsigned char b : seed)
        if (b != 0) all_zero = false;
    check(!all_zero, "the new seed is not all zero");

    char words[PCNEXT_WORDS_CAP];
    check(pcnext_seed_to_words(seed, words, sizeof words) == PCNEXT_OK, "the seed becomes words");
    int spaces = 0;
    for (const char* p = words; *p != '\0'; ++p)
        if (*p == ' ') ++spaces;
    check(spaces == 23, "there are 24 words");

    // The round trip: the words are the seed.
    std::uint8_t back[PCNEXT_SEED_BYTES]{};
    check(pcnext_words_to_seed(words, back) == PCNEXT_OK, "the words become a seed");
    check(std::memcmp(seed, back, sizeof seed) == 0, "the same seed comes back");

    // The same words on another machine give the same address. This is the whole point of the
    // core: the phone is not a second implementation of the wallet.
    const std::string phone = addressOf(seed);
    check(!phone.empty() && phone.rfind("pchy2_", 0) == 0, "the address is a hybrid address");
    check(pcnext_address_check(phone.c_str()) == PCNEXT_OK, "its own address passes the check");

    primechain::next::Seed desktop_seed{};
    std::memcpy(desktop_seed.data(), seed, desktop_seed.size());
    std::string error;
    const auto desktop_key = primechain::next::hybridKeyFromSeed(desktop_seed, error);
    check(desktop_key.has_value(), "the desktop path derives a key from the same seed");
    if (desktop_key) {
        const std::string desktop = primechain::next::addressOfKey(desktop_key->public_key);
        check(desktop == phone, "the phone and the desktop agree on the address");
    }

    // Deriving twice gives the same answer: nothing in here is random once the seed is fixed.
    check(addressOf(seed) == phone, "the address is the same the second time");

    // What a person types. Extra spaces, tabs, newlines and capitals are not mistakes.
    {
        std::string messy = "  ";
        std::string one = words;
        for (std::size_t i = 0; i < one.size(); ++i) {
            char c = one[i];
            if (c == ' ') {
                messy += (i % 3 == 0) ? "\n" : (i % 3 == 1) ? "\t " : "   ";
            } else {
                messy += (i % 5 == 0) ? static_cast<char>(c - 'a' + 'A') : c;
            }
        }
        messy += "\n";
        std::uint8_t typed[PCNEXT_SEED_BYTES]{};
        check(pcnext_words_to_seed(messy.c_str(), typed) == PCNEXT_OK, "messy words are accepted");
        check(std::memcmp(seed, typed, sizeof seed) == 0, "messy words give the same seed");
    }

    // Words that are wrong are refused, each with a reason, and nothing is written.
    {
        std::uint8_t out[PCNEXT_SEED_BYTES]{};
        std::memset(out, 0xAB, sizeof out);
        check(pcnext_words_to_seed("abandon abandon abandon", out) == PCNEXT_ERR_WORDS, "three words are refused");
        check(*pcnext_last_error() != '\0', "the refusal says why");
        check(out[0] == 0xAB, "a refused restore writes nothing");

        std::string wrong = words;
        wrong.replace(0, wrong.find(' '), "zzzznotaword");
        check(pcnext_words_to_seed(wrong.c_str(), out) == PCNEXT_ERR_WORDS, "an unknown word is refused");

        // The last word carries the checksum, so swapping two words is caught.
        std::vector<std::string> list;
        std::string w;
        for (const char* p = words;; ++p) {
            if (*p == ' ' || *p == '\0') {
                list.push_back(w);
                w.clear();
                if (*p == '\0') break;
            } else {
                w += *p;
            }
        }
        if (list.size() == 24 && list[0] != list[1]) {
            std::swap(list[0], list[1]);
            std::string swapped;
            for (const std::string& x : list) {
                if (!swapped.empty()) swapped += ' ';
                swapped += x;
            }
            check(pcnext_words_to_seed(swapped.c_str(), out) == PCNEXT_ERR_WORDS, "two swapped words are caught");
        }
    }

    // Addresses that are not ours.
    check(pcnext_address_check("") == PCNEXT_ERR_ADDRESS, "an empty address is refused");
    check(pcnext_address_check("pchy2_notvalidhex") == PCNEXT_ERR_ADDRESS, "a malformed address is refused");
    check(pcnext_address_check("1BvBMSEYstWetqTFn5Au4m4GFg7xJaNVN2") == PCNEXT_ERR_ADDRESS,
          "somebody else's chain is refused");

    // Small buffers say so rather than overrunning. A guard byte proves nothing was written past
    // the end, which is the mistake that would cost somebody their coins through a phone.
    {
        char small[8];
        std::memset(small, 0x7E, sizeof small);
        check(pcnext_seed_to_words(seed, small, 4) == PCNEXT_ERR_ARG, "a small word buffer is refused");
        check(small[5] == 0x7E, "nothing was written past a refused buffer");
        check(pcnext_address_from_seed(seed, small, 4) == PCNEXT_ERR_ARG, "a small address buffer is refused");
        check(small[5] == 0x7E, "nothing was written past the refused address buffer");
        char exact[PCNEXT_ADDRESS_CAP];
        check(pcnext_address_from_seed(seed, exact, phone.size() + 1) == PCNEXT_OK, "an exactly-sized buffer is enough");
        check(std::string(exact) == phone, "and holds the whole address");
    }

    // Null pointers are answered, not crashed on.
    check(pcnext_seed_new(nullptr) == PCNEXT_ERR_ARG, "a null seed buffer is refused");
    check(pcnext_seed_to_words(nullptr, words, sizeof words) == PCNEXT_ERR_ARG, "a null seed is refused");
    check(pcnext_seed_to_words(seed, nullptr, 0) == PCNEXT_ERR_ARG, "a null word buffer is refused");
    check(pcnext_words_to_seed(nullptr, back) == PCNEXT_ERR_ARG, "null words are refused");
    check(pcnext_words_to_seed(words, nullptr) == PCNEXT_ERR_ARG, "a null seed out is refused");
    check(pcnext_address_from_seed(nullptr, words, sizeof words) == PCNEXT_ERR_ARG, "a null seed is refused for the address");
    check(pcnext_address_check(nullptr) == PCNEXT_ERR_ARG, "a null address is refused");

    // A success clears the reason, so an app cannot show a stale error.
    check(pcnext_seed_to_words(seed, words, sizeof words) == PCNEXT_OK, "a later success");
    check(*pcnext_last_error() == '\0', "a success clears the last error");

    // Wiping, which the app must do to every seed buffer it holds.
    pcnext_wipe(seed, sizeof seed);
    bool wiped = true;
    for (unsigned char b : seed)
        if (b != 0) wiped = false;
    check(wiped, "a wiped buffer is zero");
    pcnext_wipe(nullptr, 0);  // must not crash
    check(true, "wiping nothing is allowed");

    // Known answer: these 24 words must always give this address, on every machine and every
    // build. If this check ever fails, a restore somewhere has stopped finding its coins.
    {
        const char* known =
            "abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon "
            "abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon art";
        std::uint8_t ks[PCNEXT_SEED_BYTES]{};
        if (pcnext_words_to_seed(known, ks) == PCNEXT_OK) {
            bool zero = true;
            for (unsigned char b : ks)
                if (b != 0) zero = false;
            check(zero, "the all-abandon phrase is the zero seed");
            // Pinned, not printed. A change in derivation must fail a test here rather than
            // quietly send somebody's restored wallet to an address with nothing in it.
            const std::string expected = "pchy2_382ee8ca370c8828e8d08c264e4ff284a41f5149";
            const std::string got = addressOf(ks);
            std::printf("  the zero seed's address: %s\n", got.c_str());
            check(got == expected, "the zero seed's address is the one it has always been");
        } else {
            std::printf("  (the known phrase was refused: %s)\n", pcnext_last_error());
            check(false, "the known 24-word phrase is accepted");
        }
    }

    std::printf("mobile core: %s (%d checks)\n", failures == 0 ? "PASS" : "FAIL", checks);
    return failures == 0 ? 0 : 1;
}
