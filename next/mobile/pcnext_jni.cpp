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
//         external fun planPayment(rings: LongArray, assets: Array<String>, indexes: IntArray,
//                                  amounts: Array<String>, to: String, amount: String,
//                                  pieceFee: String, nextNonce: Long): String
//         external fun signPayment(seed: ByteArray, network: String, rings: LongArray,
//                                  assets: Array<String>, indexes: IntArray, amounts: Array<String>,
//                                  to: String, amount: String, pieceFee: String, nextNonce: Long,
//                                  keyRegistered: Boolean, memo: String?): ByteArray
//     }
#include <jni.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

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

// Holdings cross as four arrays rather than an array of objects, because constructing a Java class
// from here means finding its fields by name at run time, and a rename on the Kotlin side would then
// fail at the first payment instead of at build time. Arrays of strings and numbers cannot drift.
struct Holdings {
    std::vector<std::string> assets, amounts;
    std::vector<jlong> rings;
    std::vector<jint> indexes;
    std::vector<pcnext_holding> view;  // points into the vectors above; do not copy this struct

    bool build(JNIEnv* env, jlongArray r, jobjectArray a, jintArray i, jobjectArray m) {
        if (r == nullptr || a == nullptr || i == nullptr || m == nullptr) {
            jclass cls = env->FindClass("java/lang/IllegalArgumentException");
            if (cls != nullptr) env->ThrowNew(cls, "the holdings arrays are missing");
            return false;
        }
        const jsize n = env->GetArrayLength(a);
        if (env->GetArrayLength(r) != n || env->GetArrayLength(i) != n || env->GetArrayLength(m) != n) {
            jclass cls = env->FindClass("java/lang/IllegalArgumentException");
            if (cls != nullptr) env->ThrowNew(cls, "the holdings arrays are of different lengths");
            return false;
        }
        rings.resize(static_cast<std::size_t>(n));
        indexes.resize(static_cast<std::size_t>(n));
        if (n > 0) {
            env->GetLongArrayRegion(r, 0, n, rings.data());
            env->GetIntArrayRegion(i, 0, n, indexes.data());
        }
        for (jsize k = 0; k < n; ++k) {
            auto text = [&](jobjectArray from) {
                jstring js = static_cast<jstring>(env->GetObjectArrayElement(from, k));
                if (js == nullptr) return std::string();
                const char* c = env->GetStringUTFChars(js, nullptr);
                std::string out = c == nullptr ? std::string() : std::string(c);
                if (c != nullptr) env->ReleaseStringUTFChars(js, c);
                env->DeleteLocalRef(js);
                return out;
            };
            assets.push_back(text(a));
            amounts.push_back(text(m));
        }
        for (jsize k = 0; k < n; ++k)
            view.push_back(pcnext_holding{static_cast<std::uint64_t>(rings[k]), assets[k].c_str(),
                                          static_cast<std::uint32_t>(indexes[k]), amounts[k].c_str()});
        return true;
    }
};

jstring planPayment(JNIEnv* env, jclass, jlongArray rings, jobjectArray assets, jintArray indexes,
                    jobjectArray amounts, jstring to, jstring amount, jstring piece_fee, jlong next_nonce) {
    Holdings h;
    if (!h.build(env, rings, assets, indexes, amounts)) return nullptr;
    if (to == nullptr || amount == nullptr || piece_fee == nullptr) {
        jclass cls = env->FindClass("java/lang/IllegalArgumentException");
        if (cls != nullptr) env->ThrowNew(cls, "the receiver, amount and fee are all needed");
        return nullptr;
    }
    const char* to_c = env->GetStringUTFChars(to, nullptr);
    const char* amount_c = env->GetStringUTFChars(amount, nullptr);
    const char* fee_c = env->GetStringUTFChars(piece_fee, nullptr);
    std::vector<char> out(1 << 16);
    const int r = (to_c && amount_c && fee_c)
                      ? pcnext_plan_payment(h.view.data(), h.view.size(), to_c, amount_c, fee_c,
                                            static_cast<std::uint64_t>(next_nonce), out.data(), out.size())
                      : PCNEXT_ERR_ARG;
    if (to_c) env->ReleaseStringUTFChars(to, to_c);
    if (amount_c) env->ReleaseStringUTFChars(amount, amount_c);
    if (fee_c) env->ReleaseStringUTFChars(piece_fee, fee_c);
    if (r != PCNEXT_OK) {
        throwWith(env, "the payment could not be planned");
        return nullptr;
    }
    return env->NewStringUTF(out.data());
}

jbyteArray signPayment(JNIEnv* env, jclass, jbyteArray seed_in, jstring network, jlongArray rings,
                       jobjectArray assets, jintArray indexes, jobjectArray amounts, jstring to, jstring amount,
                       jstring piece_fee, jlong next_nonce, jboolean key_registered, jstring memo) {
    std::uint8_t seed[PCNEXT_SEED_BYTES];
    if (!takeSeed(env, seed_in, seed)) return nullptr;
    Holdings h;
    if (!h.build(env, rings, assets, indexes, amounts)) {
        pcnext_wipe(seed, sizeof seed);
        return nullptr;
    }
    if (network == nullptr || to == nullptr || amount == nullptr || piece_fee == nullptr) {
        pcnext_wipe(seed, sizeof seed);
        jclass cls = env->FindClass("java/lang/IllegalArgumentException");
        if (cls != nullptr) env->ThrowNew(cls, "the network, receiver, amount and fee are all needed");
        return nullptr;
    }
    const char* net_c = env->GetStringUTFChars(network, nullptr);
    const char* to_c = env->GetStringUTFChars(to, nullptr);
    const char* amount_c = env->GetStringUTFChars(amount, nullptr);
    const char* fee_c = env->GetStringUTFChars(piece_fee, nullptr);
    const char* memo_c = memo == nullptr ? nullptr : env->GetStringUTFChars(memo, nullptr);
    std::vector<std::uint8_t> frame(1 << 20);
    std::size_t len = 0;
    const int r = (net_c && to_c && amount_c && fee_c)
                      ? pcnext_sign_payment(seed, net_c, h.view.data(), h.view.size(), to_c, amount_c, fee_c,
                                            static_cast<std::uint64_t>(next_nonce),
                                            key_registered == JNI_TRUE ? 1 : 0, memo_c, frame.data(), frame.size(),
                                            &len)
                      : PCNEXT_ERR_ARG;
    pcnext_wipe(seed, sizeof seed);
    if (net_c) env->ReleaseStringUTFChars(network, net_c);
    if (to_c) env->ReleaseStringUTFChars(to, to_c);
    if (amount_c) env->ReleaseStringUTFChars(amount, amount_c);
    if (fee_c) env->ReleaseStringUTFChars(piece_fee, fee_c);
    if (memo_c) env->ReleaseStringUTFChars(memo, memo_c);
    if (r != PCNEXT_OK) {
        throwWith(env, "the payment could not be signed");
        return nullptr;
    }
    jbyteArray out = env->NewByteArray(static_cast<jsize>(len));
    if (out != nullptr)
        env->SetByteArrayRegion(out, 0, static_cast<jsize>(len), reinterpret_cast<const jbyte*>(frame.data()));
    return out;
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
    {const_cast<char*>("planPayment"),
     const_cast<char*>("([J[Ljava/lang/String;[I[Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;"
                       "Ljava/lang/String;J)Ljava/lang/String;"),
     reinterpret_cast<void*>(planPayment)},
    {const_cast<char*>("signPayment"),
     const_cast<char*>("([BLjava/lang/String;[J[Ljava/lang/String;[I[Ljava/lang/String;Ljava/lang/String;"
                       "Ljava/lang/String;Ljava/lang/String;JZLjava/lang/String;)[B"),
     reinterpret_cast<void*>(signPayment)},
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
