// The Java form of what the app's Kotlin object declares. This exists so the JNI layer can be run
// here, not only compiled: the class name and every signature must match next/mobile/pcnext_jni.cpp,
// and RegisterNatives checks them when the library loads.
package com.primechain.wallet;

public final class PcNext {
    private PcNext() {}

    public static native int abiVersion();
    public static native String build();
    public static native byte[] seedNew();
    public static native String seedToWords(byte[] seed);
    public static native byte[] wordsToSeed(String words);
    public static native String addressFromSeed(byte[] seed);
    public static native boolean addressValid(String address);
    public static native void wipe(byte[] seed);
}
