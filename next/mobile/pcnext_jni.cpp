// The JNI wrapper over the phone core (docs/phone-app.md). Kotlin never sees C; it sees the methods
// of one class, and this file is the only place that knows about both sides.
//
// Two choices worth stating. First, the natives are bound with RegisterNatives in JNI_OnLoad rather
// than by mangled names, so the class name lives in one constant below and a mismatch fails loudly
// when the library loads, with a message, instead of as an UnsatisfiedLinkError at the first tap.
// Second, a failure throws with the core's own reason rather than returning null, because a wallet
// that silently does nothing is worse than one that stops and says why.
//
// The Kotlin side this expects (the app repo declares it; change kClassName with it):
//
//     package com.primechain.wallet
//     object PcNext {
//         init { System.loadLibrary("pcnext") }
//         external fun abiVersion(): Int
//         external fun build(): String
//         external fun seedNew(): ByteArray
//         external fun seedToWords(seed: ByteArray): String
//         external fun wordsToSeed(words: String): ByteArray
//         external fun addressFromSeed(seed: ByteArray): String
//         external fun addressValid(address: String): Boolean
//         external fun wipe(seed: ByteArray)
//     }
#include <jni.h>

#include <cstdint>
#include <cstring>
#include <string>

#include "pcnext_mobile.h"

namespace {

const char* const kClassName = "com/primechain/wallet/PcNext";

void throwWith(JNIEnv* env, const char* what) {
    jclass cls = env->FindClass("java/lang/IllegalStateException");
    if (cls == nullptr) return;  // an exception is already pending
    const char* why = pcnext_last_error();
    const std::string message = (why != nullptr && *why != '\0') ? std::string(what) + ": " + why : std::string(what);
    env->ThrowNew(cls, message.c_str());
}

// A seed out of a Java byte array, into a buffer this file owns and wipes. Returns false with an
// exception pending if the array is not a seed.
bool takeSeed(JNIEnv* env, jbyteArray in, std::uint8_t* out) {
    if (in == nullptr) {
        jclass cls = env->FindClass("java/lang/IllegalArgumentException");
        if (cls != nullptr) env->ThrowNew(cls, "no seed given");
        return false;
    }
    if (env->GetArrayLength(in) != PCNEXT_SEED_BYTES) {
        jclass cls = env->FindClass("java/lang/IllegalArgumentException");
        if (cls != nullptr) env->ThrowNew(cls, "a seed is 32 bytes");
        return false;
    }
    env->GetByteArrayRegion(in, 0, PCNEXT_SEED_BYTES, reinterpret_cast<jbyte*>(out));
    return env->ExceptionCheck() == JNI_FALSE;
}

jint abiVersion(JNIEnv*, jclass) { return pcnext_abi_version(); }

jstring build(JNIEnv* env, jclass) { return env->NewStringUTF(pcnext_build()); }

jbyteArray seedNew(JNIEnv* env, jclass) {
    std::uint8_t seed[PCNEXT_SEED_BYTES];
    if (pcnext_seed_new(seed) != PCNEXT_OK) {
        throwWith(env, "no new wallet was made");
        return nullptr;
    }
    jbyteArray out = env->NewByteArray(PCNEXT_SEED_BYTES);
    if (out != nullptr) env->SetByteArrayRegion(out, 0, PCNEXT_SEED_BYTES, reinterpret_cast<const jbyte*>(seed));
    pcnext_wipe(seed, sizeof seed);
    return out;
}

jstring seedToWords(JNIEnv* env, jclass, jbyteArray in) {
    std::uint8_t seed[PCNEXT_SEED_BYTES];
    if (!takeSeed(env, in, seed)) return nullptr;
    char words[PCNEXT_WORDS_CAP];
    const int r = pcnext_seed_to_words(seed, words, sizeof words);
    pcnext_wipe(seed, sizeof seed);
    if (r != PCNEXT_OK) {
        pcnext_wipe(words, sizeof words);
        throwWith(env, "the words could not be made");
        return nullptr;
    }
    jstring out = env->NewStringUTF(words);
    // Our copy goes; the String the caller now holds is the app's to forget.
    pcnext_wipe(words, sizeof words);
    return out;
}

jbyteArray wordsToSeed(JNIEnv* env, jclass, jstring in) {
    if (in == nullptr) {
        jclass cls = env->FindClass("java/lang/IllegalArgumentException");
        if (cls != nullptr) env->ThrowNew(cls, "no words given");
        return nullptr;
    }
    const char* words = env->GetStringUTFChars(in, nullptr);
    if (words == nullptr) return nullptr;  // out of memory, exception pending
    std::uint8_t seed[PCNEXT_SEED_BYTES];
    const int r = pcnext_words_to_seed(words, seed);
    env->ReleaseStringUTFChars(in, words);
    if (r != PCNEXT_OK) {
        pcnext_wipe(seed, sizeof seed);
        throwWith(env, "those are not the 24 words");
        return nullptr;
    }
    jbyteArray out = env->NewByteArray(PCNEXT_SEED_BYTES);
    if (out != nullptr) env->SetByteArrayRegion(out, 0, PCNEXT_SEED_BYTES, reinterpret_cast<const jbyte*>(seed));
    pcnext_wipe(seed, sizeof seed);
    return out;
}

jstring addressFromSeed(JNIEnv* env, jclass, jbyteArray in) {
    std::uint8_t seed[PCNEXT_SEED_BYTES];
    if (!takeSeed(env, in, seed)) return nullptr;
    char address[PCNEXT_ADDRESS_CAP];
    const int r = pcnext_address_from_seed(seed, address, sizeof address);
    pcnext_wipe(seed, sizeof seed);
    if (r != PCNEXT_OK) {
        throwWith(env, "the address could not be derived");
        return nullptr;
    }
    return env->NewStringUTF(address);
}

jboolean addressValid(JNIEnv* env, jclass, jstring in) {
    if (in == nullptr) return JNI_FALSE;
    const char* address = env->GetStringUTFChars(in, nullptr);
    if (address == nullptr) return JNI_FALSE;
    const int r = pcnext_address_check(address);
    env->ReleaseStringUTFChars(in, address);
    return r == PCNEXT_OK ? JNI_TRUE : JNI_FALSE;
}

// Zero a byte array the app is finished with. Java cannot be made to forget a String, so the app
// should keep a seed in a ByteArray and call this, not hold it as text.
void wipe(JNIEnv* env, jclass, jbyteArray in) {
    if (in == nullptr) return;
    const jsize n = env->GetArrayLength(in);
    if (n <= 0) return;
    void* p = env->GetPrimitiveArrayCritical(in, nullptr);
    if (p == nullptr) return;
    pcnext_wipe(p, static_cast<size_t>(n));
    env->ReleasePrimitiveArrayCritical(in, p, 0);
}

const JNINativeMethod kMethods[] = {
    {const_cast<char*>("abiVersion"), const_cast<char*>("()I"), reinterpret_cast<void*>(abiVersion)},
    {const_cast<char*>("build"), const_cast<char*>("()Ljava/lang/String;"), reinterpret_cast<void*>(build)},
    {const_cast<char*>("seedNew"), const_cast<char*>("()[B"), reinterpret_cast<void*>(seedNew)},
    {const_cast<char*>("seedToWords"), const_cast<char*>("([B)Ljava/lang/String;"), reinterpret_cast<void*>(seedToWords)},
    {const_cast<char*>("wordsToSeed"), const_cast<char*>("(Ljava/lang/String;)[B"), reinterpret_cast<void*>(wordsToSeed)},
    {const_cast<char*>("addressFromSeed"), const_cast<char*>("([B)Ljava/lang/String;"),
     reinterpret_cast<void*>(addressFromSeed)},
    {const_cast<char*>("addressValid"), const_cast<char*>("(Ljava/lang/String;)Z"), reinterpret_cast<void*>(addressValid)},
    {const_cast<char*>("wipe"), const_cast<char*>("([B)V"), reinterpret_cast<void*>(wipe)},
};

}  // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
    jclass cls = env->FindClass(kClassName);
    if (cls == nullptr) return JNI_ERR;  // the class name here and in Kotlin disagree
    const int count = static_cast<int>(sizeof kMethods / sizeof kMethods[0]);
    if (env->RegisterNatives(cls, kMethods, count) != JNI_OK) return JNI_ERR;
    return JNI_VERSION_1_6;
}
