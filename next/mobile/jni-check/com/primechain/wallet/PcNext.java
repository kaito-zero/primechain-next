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

    // Holdings cross as four arrays of the same length, not as objects: a renamed field on this side
    // would otherwise fail at the first payment rather than at build time.
    public static native String planPayment(long[] rings, String[] assets, int[] indexes, String[] amounts,
                                            String to, String amount, String pieceFee, long nextNonce);

    public static native byte[] signPayment(byte[] seed, String network, long[] rings, String[] assets,
                                            int[] indexes, String[] amounts, String to, String amount,
                                            String pieceFee, long nextNonce, boolean keyRegistered, String memo);
}
