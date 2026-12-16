# Testnet genesis files

## pcnext-testnet-4

- File: `pcnext-testnet-4-genesis.txt` (the three validators' public records; no keys or secrets)
- SHA-256 of the file: `e8fde5f15e7433d8ca82bdbc6e85cd6513b7370079c94ce4d7561787b1e95458`
- Genesis digest the nodes report: `5bad4f843017f33d240eb254098cbd0bfaaa92ad318572181b2d19638c0a4de1`
- Needs a build from commit 0787749 or later (the file sets shorter ring mortgage periods)

Public ports on every validator (192.81.209.230, 137.184.129.231, 134.209.215.17): **9339** (mining,
wallet, transactions) and **9341** (block downloads).

A follower (an independent, verified copy of the chain, with the index for history and queries):

```
network = pcnext-testnet-4
data_dir = /path/to/follower
genesis = /path/to/pcnext-testnet-4-genesis.txt
public_listen = 127.0.0.1:9439
upstream = 192.81.209.230:9339
block_peer = 192.81.209.230:9341
block_peer = 137.184.129.231:9341
block_peer = 134.209.215.17:9341
index = true
```

`primechain-next-validator follow --config follower.conf`

Mining: `primechain-next-miner mine --network pcnext-testnet-4 --key FILE --connect 192.81.209.230:9339`
(more `--connect` for the other validators).

Testnets are disposable: a reset brings a new genesis file here.
