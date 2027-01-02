// Planning a payment out of a mix of primes (t1b-commands.md). This was the desktop wallet's own
// code until 2027-01-01, when the phone needed it too (docs/phone-app.md). It moved here rather
// than being written a second time: an amount lives per prime, so choosing which primes to spend
// and what fee they owe is money logic, and two implementations of money logic is one too many.
//
// Nothing in here talks to a node, reads a file or prints. It is given holdings and payments and
// returns transfers with no signature, so the same function serves a command line, a phone and a
// test.
#ifndef PRIMECHAIN_NEXT_PAYMENT_PLAN_HPP
#define PRIMECHAIN_NEXT_PAYMENT_PLAN_HPP

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "primechain_next/model.hpp"
#include "primechain_next/numbers.hpp"
#include "primechain_next/wire.hpp"

namespace primechain::next {

// One payment: an address and an amount (a line of a send-many file).
struct PaymentLine {
    Address to;
    Amount amount;
    std::size_t number{0};  // the line number in the file (0: not from a file)
};

struct PlannedTransfer {
    Transfer t;
    std::vector<std::size_t> lines;  // the file lines it pays
};

// Which holdings a payment may spend. Coins of the main chain and of every ring are the same unit.
struct CoinChoice {
    // 0: main-chain primes only. N: coins of ring N only. Empty: main-chain primes first and ring coins
    // when those run out (founder's decision, 2027-01-02: ring coins come in very small pieces, and each
    // piece costs a fee and room in a block).
    std::optional<std::uint64_t> ring{0};
    static CoinChoice mainThenRings() { return CoinChoice{std::nullopt}; }
};

// Plans transfers that pay `lines` from the holdings `coins` allows, fewest assets first (largest holdings
// first), a line never split between transfers, at most `max_outputs` outputs and `max_inputs` assets per
// transfer. Transfer i gets nonces[i]. Empty with `error` if funds are short.
// The fee is `rate` for each piece: each output, one prime to one receiver, and `extra` more (a note or a bank
// transaction: 2). It comes from one holding (the engine takes it in one asset), so how many outputs there are
// and what is left to pay with depend on each other: a transfer is planned again until its fee covers it.
// A transfer that touches a ring coin has version 2, any other version 1.
std::vector<PlannedTransfer> planPayment(const std::vector<wire::AccountHolding>& hs, const std::vector<PaymentLine>& lines,
                                         const Amount& rate, std::size_t max_outputs, std::size_t max_inputs,
                                         const std::vector<std::uint64_t>& nonces, const Address& me,
                                         const std::string& asset_only, const std::string& network_id, std::string& error,
                                         std::size_t extra = 0, CoinChoice coins = {});

}  // namespace primechain::next

#endif  // PRIMECHAIN_NEXT_PAYMENT_PLAN_HPP
