# Testnet genesis files

## pcnext-testnet-9

- File: `pcnext-testnet-9-genesis.txt` (the three validators' public records; no keys or secrets)
- SHA-256 of the file: `feb856dbc6fb5947942b0a786ff303eddfa24efd7eb24c0f2aca336844d82fb6`
- Genesis digest the nodes report: `c85ccce5214ed1af9c7ef0441f0c02a3a55f7be02b7080ca77e9728f1f7677c5`
- Needs a build from commit b698e25 or later (cubic rings, curve work in each closing prime, and the row index that stores cubic rows; commit 8651241 runs the chain but stops at the first cubic rows). Cubic rings are on from genesis (`parameter 86 3`); curve work was turned on by vote at height 1420 (48-bit fields, 2 items per closing prime).

## pcnext-testnet-8 (ended at height 24,859)

- File: `pcnext-testnet-8-genesis.txt` (the three validators' public records; no keys or secrets)
- SHA-256 of the file: `52a1ef95d934e4432c008cc71cfc7e32624941530d7a85f7611a1691f900a22c`
- Genesis digest the nodes report: `c0a13eb7a82aefc6844ff93dcb72a2ae132b25563b08510e37b5a4c5756bbc71`
- Needed a build from commit 3aece78 or later (validator pay and the removal of a validator that signs twice change the rules).

## pcnext-testnet-7 (ended at height 22,001)

- File: `pcnext-testnet-7-genesis.txt` (the three validators' public records; no keys or secrets)
- SHA-256 of the file: `4be3e59d725bfa42d978fd475ad579b0b9f944dec4df5092c88d1f3b3e136128`
- Genesis digest the nodes report: `091b5800fd7051f28cc9859694948ee4084544f4b4a3d02e58a352d4e67a5c18`
- Needs a build from commit f3ecda8 or later (the Fed tax, block limits and the fee per piece change the rules). A follower needs no Rust:
  configure with `-DPRIMECHAIN_WITHOUT_PLONKY3=ON` for a miner, a follower or a wallet without cash

Public ports on every validator (192.81.209.230, 137.184.129.231, 134.209.215.17): **9339** (mining,
wallet, transactions) and **9341** (block downloads).

A follower (an independent, verified copy of the chain, with the index for history and queries):

```
network = pcnext-testnet-9
data_dir = /path/to/follower
genesis = /path/to/pcnext-testnet-9-genesis.txt
public_listen = 127.0.0.1:9439
upstream = 192.81.209.230:9339
block_peer = 192.81.209.230:9341
block_peer = 137.184.129.231:9341
block_peer = 134.209.215.17:9341
index = true
```

`primechain-next-validator follow --config follower.conf`

Mining: `primechain-next-miner mine --network pcnext-testnet-9 --key FILE --connect 192.81.209.230:9339`
(more `--connect` for the other validators). Curve work at 48 bits is found by the built-in finder;
above 62 bits a miner needs `--curve-finder "python3 next/tools/curvework/find.py find"` and cypari2
(docs/curve-work.md).

Testnets are disposable: a reset brings a new genesis file here.
