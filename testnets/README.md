# Testnet genesis files

## pcnext-testnet-7

- File: `pcnext-testnet-7-genesis.txt` (the three validators' public records; no keys or secrets)
- SHA-256 of the file: `4be3e59d725bfa42d978fd475ad579b0b9f944dec4df5092c88d1f3b3e136128`
- Genesis digest the nodes report: `091b5800fd7051f28cc9859694948ee4084544f4b4a3d02e58a352d4e67a5c18`
- Needs a build from commit f3ecda8 or later (the Fed tax, block limits and the fee per piece change the rules). A follower needs no Rust:
  configure with `-DPRIMECHAIN_WITHOUT_PLONKY3=ON` for a miner, a follower or a wallet without cash

Public ports on every validator (192.81.209.230, 137.184.129.231, 134.209.215.17): **9339** (mining,
wallet, transactions) and **9341** (block downloads).

A follower (an independent, verified copy of the chain, with the index for history and queries):

```
network = pcnext-testnet-7
data_dir = /path/to/follower
genesis = /path/to/pcnext-testnet-7-genesis.txt
public_listen = 127.0.0.1:9439
upstream = 192.81.209.230:9339
block_peer = 192.81.209.230:9341
block_peer = 137.184.129.231:9341
block_peer = 134.209.215.17:9341
index = true
```

`primechain-next-validator follow --config follower.conf`

Mining: `primechain-next-miner mine --network pcnext-testnet-7 --key FILE --connect 192.81.209.230:9339`
(more `--connect` for the other validators).

Testnets are disposable: a reset brings a new genesis file here.
