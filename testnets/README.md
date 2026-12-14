# Testnet genesis files

## pcnext-testnet-3

- File: `pcnext-testnet-3-genesis.txt` (the three validators' public records; no keys or secrets)
- SHA-256 of the file: `7b60d449d4ef06a9dfb08157d105131b3961ab3c018e902580f1139c7d6521bf`
- Genesis digest the nodes report: `375384c6c6438d36b9cc6f82eba80b9b78fb182f2b42ce65b37b09fe4702dafc`

Public ports on every validator (192.81.209.230, 137.184.129.231, 134.209.215.17): **9339** (mining,
wallet, transactions) and **9341** (block downloads).

A follower (an independent, verified copy of the chain, with the index for history and queries):

```
network = pcnext-testnet-3
data_dir = /path/to/follower
genesis = /path/to/pcnext-testnet-3-genesis.txt
public_listen = 127.0.0.1:9439
upstream = 192.81.209.230:9339
block_peer = 192.81.209.230:9341
block_peer = 137.184.129.231:9341
block_peer = 134.209.215.17:9341
index = true
```

`primechain-next-validator follow --config follower.conf`

Mining: `primechain-next-miner mine --network pcnext-testnet-3 --key FILE --connect 192.81.209.230:9339`
(more `--connect` for the other validators).

Testnets are disposable: a reset brings a new genesis file here.
