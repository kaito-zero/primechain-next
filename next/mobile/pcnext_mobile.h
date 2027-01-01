// The phone core's C boundary (docs/phone-app.md). Plain C on purpose: JNI can call it as it
// stands, and a Swift binding later needs nothing new. No C++ type crosses this line, every
// buffer carries its capacity, and every amount is a decimal string, because an amount is a
// 128-bit unsigned number and neither Java nor Kotlin has one.
//
// What the caller owes: the seed is the wallet. Keep it encrypted at rest under a hardware-backed
// key, pass it in only for the moment of a call, and wipe the buffer with pcnext_wipe afterwards.
// Nothing here writes a file, opens a socket or logs; the app does the network and the storage.
#ifndef PCNEXT_MOBILE_H
#define PCNEXT_MOBILE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// This boundary's version. It rises when a function changes shape, so an app built against an
// older core refuses to run rather than misreading a struct.
#define PCNEXT_ABI_VERSION 1

#define PCNEXT_OK 0
#define PCNEXT_ERR_ARG 1     // a null pointer, or a buffer too small (cap says how small)
#define PCNEXT_ERR_WORDS 2   // not 24 words, an unknown word, or the checksum fails
#define PCNEXT_ERR_RANDOM 3  // the system refused randomness; do not carry on
#define PCNEXT_ERR_KEY 4     // the seed did not yield a key (should not happen)
#define PCNEXT_ERR_ADDRESS 5 // not an address of this chain

#define PCNEXT_SEED_BYTES 32
#define PCNEXT_WORDS_CAP 256    // 24 words and their spaces, with room to spare
#define PCNEXT_ADDRESS_CAP 64   // "pchy2_" and 40 hex characters, with room to spare

int pcnext_abi_version(void);

// The build this core was compiled from, for an about screen and for bug reports.
const char* pcnext_build(void);

// Why the last call on this thread failed, in plain words. Never null; empty after a success.
// Valid until the next call on the same thread.
const char* pcnext_last_error(void);

// A new wallet: 32 random bytes from the system. PCNEXT_ERR_RANDOM means no wallet was made.
int pcnext_seed_new(uint8_t* seed);

// The 24 backup words of a seed, space separated, written into out (cap >= PCNEXT_WORDS_CAP).
int pcnext_seed_to_words(const uint8_t* seed, char* out, size_t cap);

// The seed of 24 words. Words may be separated by any run of spaces, tabs or newlines, and are
// matched in lower case, so a restore screen need not tidy what was typed.
int pcnext_words_to_seed(const char* words, uint8_t* seed);

// The address of a seed (cap >= PCNEXT_ADDRESS_CAP). This derives the key, which takes a few
// milliseconds, so call it off the main thread and keep the answer.
int pcnext_address_from_seed(const uint8_t* seed, char* out, size_t cap);

// PCNEXT_OK if this is an address a person can be paid at, so a send screen can say so before
// anything is signed.
int pcnext_address_check(const char* address);

// Zero a buffer in a way the compiler may not remove. Use it on every seed and word buffer.
void pcnext_wipe(void* p, size_t n);

#ifdef __cplusplus
}  // extern "C"
#endif

#endif  // PCNEXT_MOBILE_H
