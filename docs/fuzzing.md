# Fuzzing the decoders

`primechain-next-wire-tests fuzz` mutates sample frames at random. This adds a coverage-guided
target, `primechain-next-decode-fuzz` (libFuzzer), for every decoder that reads bytes from outside:
frames on each port, the model objects inside them, consensus certificates, seals and values,
local query requests and answers, and the ring records.

## Build and run

Clang with its sanitizer runtimes (`libclang-rt-18-dev` on Ubuntu), in a build directory of its own:

```
CC=clang CXX=clang++ cmake -S . -B build-fuzz -DPRIMECHAIN_FUZZ=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fsanitize=fuzzer-no-link" \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fsanitize=fuzzer-no-link" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build-fuzz --target primechain-next-decode-fuzz primechain-next-wire-tests

mkdir -p corpus seeds crashes
build-fuzz/primechain-next-wire-tests seeds seeds        # valid frames and objects to start from
UBSAN_OPTIONS=halt_on_error=1 ASAN_OPTIONS=detect_leaks=0 \
  build-fuzz/primechain-next-decode-fuzz corpus seeds -max_len=200000 -timeout=20 -artifact_prefix=crashes/
```

A crash input lands in `crashes/`; run the target on that file alone to reproduce it.

## What it checks

The first byte of an input picks the target (`decode_fuzz.cpp`). Beyond no crash and no
sanitizer report:

- an accepted frame re-encodes to the same bytes;
- an accepted block, transfer, range, governance, note or bank transaction re-encodes to the
  same bytes;
- `checkPratt` never accepts a number that GMP finds composite.

## Runs

| Date | Build | Time | Inputs | Coverage | Findings |
|---|---|---|---|---|---|
| 2026-12-14 | 9fe2c9a | 40 min, 1 core, ASan + UBSan | 41.0 million | 6,771 edges, 2,300 corpus inputs | none |

The 2026-12-14 run reached every target, but the standalone certificate, seal and value targets
(11 to 13) kept only a few inputs each: they have no seeds of their own yet, and are mostly reached
through the proposal and decision frames of target 2. The query socket's three newest request
types (NOTES, BANKS, RINGS) were refused by `decodeTyped` as "unknown type" rather than as local
query messages; the same refusal either way, now with the right reason.
