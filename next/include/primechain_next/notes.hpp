#pragma once
// M2 Notes, part 1: the open notes in the state (monetary-layer.md, "Loans as promissory notes"; the
// transaction is NoteTx in model.hpp). An open note: issuer, holder, schedule, what has been paid so far,
// and the endorsers who answer for it (with recourse). A fully paid note leaves the table; its history
// stays in the blocks (the issuer's credit record). Overdue is computed, never stored.
//
// The table is committed by the block header's finance_root (zero while no note is open, so blocks
// before the first note keep their hash) and, when non-zero, by the state root.
#include "primechain_next/codec.hpp"
#include "primechain_next/model.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace primechain::next {

struct Note {
    Address issuer;
    Address holder;
    std::vector<NotePayment> schedule;  // strictly increasing heights
    Amount paid;                        // applied to the oldest payments first
    std::uint64_t issued{0};            // the main block of the issue
    std::vector<Address> recourse;      // endorsers with recourse, in order of endorsement
    bool operator==(const Note&) const = default;
};

using NoteTable = std::map<Hash256, Note>;

// A ring pledged as security for a note (ring mortgages, 2026-12-12): the note's holder is the lender. The
// ring's payee cannot change while the lien stands; it ends when the note is paid, or when the holder
// claims the ring after a payment stays unpaid `grace` blocks past its height.
struct RingLien {
    Hash256 note{};
    std::uint64_t grace{0};
    Address owner;  // the payee when pledged; gets the ring's income back once nothing is overdue
    bool operator==(const RingLien&) const = default;
};
using LienTable = std::map<std::uint64_t, RingLien>;  // by ring number

// Ring mortgages, part 2 (monetary-layer.md, "A mortgage on a ring, step by step"; 2026-12-13): a claim past
// the grace starts an auction, not a seizure. The lender's credit bid (the debt, without paying) stands from
// the start; anyone may bid more, in primes locked at auctionEscrowAddress() (an outbid bid is returned at
// once). At the end the best bid wins: the lender is paid what is owed and the owner gets the surplus; if the
// lender's credit bid stands, the lender takes the ring and the debt is cancelled. Repaying in full meanwhile
// ends the auction and returns the bid.
constexpr std::uint64_t kBlocksPerDay = 11520;             // a block every ~7.5 s (kBlocksPerYear / 365)
constexpr std::uint64_t kLienMinGrace = 30 * kBlocksPerDay;  // the shortest grace of a ring mortgage (30 days)
constexpr std::uint64_t kAuctionBlocks = 7 * kBlocksPerDay;  // how long a ring auction runs (a week)
struct RingAuction {
    Hash256 note{};
    Address lender;                // the note's holder at the claim (its credit bid)
    Address owner;                 // the ring's owner, who gets any surplus
    Amount debt;                   // what the note still owed at the claim: the lender's credit bid
    std::uint64_t end{0};          // closes at the end of this block
    Address best;                  // the best bidder (the lender until someone bids more)
    Amount best_amount;            // its bid: cash, plus the debt for the lender
    std::vector<NoteMoney> cash;   // the primes locked for the best bid
    bool operator==(const RingAuction&) const = default;
};
using AuctionTable = std::map<std::uint64_t, RingAuction>;  // by ring number

// Account liens (monetary-layer.md, "Account liens"; 2026-12-13). While a payment of an account-lien note is
// overdue, its issuer's address is arrested: it can only pay its overdue account-lien notes; at the end of
// every block its balances go to their holders (oldest note first; main-chain primes, then ring primes,
// smallest first; at face value); and the income of the rings it is payee of goes to the holder of its
// oldest overdue account-lien note, counting toward that note, until nothing is overdue.
constexpr std::size_t kMaxAccountLiens = 8;      // open account-lien notes per issuer
constexpr std::size_t kMaxSweepMoves = 256;      // assets moved from one arrested address per block
struct RingDiversion {
    Hash256 note{};  // the account-lien note the ring's income is counted toward
    Address owner;   // the arrested payee, who gets the income back
    bool operator==(const RingDiversion&) const = default;
};
using DiversionTable = std::map<std::uint64_t, RingDiversion>;  // by ring number

// The sum of the schedule (nullopt on overflow).
std::optional<Amount> noteTotal(const std::vector<NotePayment>& schedule);
// What falls due by the end of block `height` (payments at heights <= height).
Amount noteDueBy(const Note& note, std::uint64_t height);
// What is still to pay (total - paid).
Amount noteOutstanding(const Note& note);
// At chain height `height` (the last block applied): a payment due at or before it is not fully paid.
bool noteOverdue(const Note& note, std::uint64_t height);
// The amount overdue at `height` (0 if none).
Amount noteOverdueAmount(const Note& note, std::uint64_t height);
// The next payment not yet fully covered by `paid` (nullopt when everything is paid).
std::optional<NotePayment> noteNextPayment(const Note& note);

void encode(Writer& w, const Hash256& id, const Note& note);
bool decode(Reader& r, Hash256& id, Note& note, std::size_t max_text);
// finance_root: zero for an empty table, else sha3 over every open note in ID order.
Hash256 financeRoot(const NoteTable& notes);

}  // namespace primechain::next
