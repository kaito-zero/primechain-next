// Java calling the phone core through JNI, end to end. Whatever this proves, a phone does too:
// the same library, the same signatures, the same answers.
import com.primechain.wallet.PcNext;

import java.util.Arrays;

public final class Check {
    static int checks = 0;
    static int failures = 0;

    static void check(boolean ok, String what) {
        ++checks;
        if (!ok) {
            ++failures;
            System.out.println("  FAIL: " + what);
        }
    }

    public static void main(String[] args) {
        System.loadLibrary("pcnext");
        System.out.println("jni check");

        check(PcNext.abiVersion() == 1, "the ABI version is 1");
        check(PcNext.build() != null && !PcNext.build().isEmpty(), "the build is named");

        // A wallet made through JNI.
        byte[] seed = PcNext.seedNew();
        check(seed != null && seed.length == 32, "a new seed is 32 bytes");
        boolean zero = true;
        for (byte b : seed) if (b != 0) zero = false;
        check(!zero, "the seed is not all zero");

        String words = PcNext.seedToWords(seed);
        check(words != null && words.split(" ").length == 24, "there are 24 words");

        byte[] back = PcNext.wordsToSeed(words);
        check(Arrays.equals(seed, back), "the words give the same seed back");

        String address = PcNext.addressFromSeed(seed);
        check(address != null && address.startsWith("pchy2_"), "the address is a hybrid address");
        check(PcNext.addressValid(address), "its own address is valid");
        check(address.equals(PcNext.addressFromSeed(back)), "the restored seed gives the same address");

        // The pinned phrase: Java must reach the address the C++ tests pin, or a restore on a phone
        // would land somewhere else.
        StringBuilder known = new StringBuilder();
        for (int i = 0; i < 23; ++i) known.append("abandon ");
        known.append("art");
        byte[] ks = PcNext.wordsToSeed(known.toString());
        String pinned = PcNext.addressFromSeed(ks);
        System.out.println("  the zero seed's address: " + pinned);
        check("pchy2_382ee8ca370c8828e8d08c264e4ff284a41f5149".equals(pinned),
              "Java reaches the same pinned address as C++");

        // Failures arrive as exceptions carrying the reason, not as nulls.
        try {
            PcNext.wordsToSeed("abandon abandon abandon");
            check(false, "three words should have thrown");
        } catch (IllegalStateException e) {
            check(e.getMessage() != null && e.getMessage().contains(":"), "the throw carries the core's reason");
        }
        try {
            PcNext.addressFromSeed(new byte[8]);
            check(false, "a short seed should have thrown");
        } catch (IllegalArgumentException e) {
            check(true, "a short seed is refused as an argument error");
        }
        try {
            PcNext.seedToWords(null);
            check(false, "a null seed should have thrown");
        } catch (IllegalArgumentException e) {
            check(true, "a null seed is refused");
        }
        check(!PcNext.addressValid("1BvBMSEYstWetqTFn5Au4m4GFg7xJaNVN2"), "another chain's address is not valid");
        check(!PcNext.addressValid(null), "a null address is not valid");

        // Wiping through JNI, which is how the app forgets a seed.
        PcNext.wipe(seed);
        boolean wiped = true;
        for (byte b : seed) if (b != 0) wiped = false;
        check(wiped, "wipe zeroes the array Java holds");

        System.out.println("jni check: " + (failures == 0 ? "PASS" : "FAIL") + " (" + checks + " checks)");
        if (failures != 0) System.exit(1);
    }
}
