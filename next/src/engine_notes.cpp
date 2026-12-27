// M2 Notes, part 1 (monetary-layer.md, "Loans as promissory notes"): NOTE_ISSUE, NOTE_ENDORSE, NOTE_PAY.
// Form and signatures at submission; state (nonce, balances, the note) at inclusion. Every check comes
// before the first change, so a refused note transaction leaves the engine as it was.
#include "primechain_next/engine.hpp"
#include "primechain_next/merkle.hpp"

#include <algorithm>
#include <stdexcept>

namespace primechain::next {
namespace {

std::optional<Amount> moneyTotal(const std::vector<NoteMoney>& money) {
    Amount total;
    for (const auto& m : money) {
        const auto sum = total.add(m.amount);
        if (!sum) return std::nullopt;
        total = *sum;
    }
    return total;
}

}  // namespace

// True if a waiting transaction may still change the note `n` names (its issue or an endorsement is
// waiting): then its state is judged at inclusion only, as before.
bool Engine::noteStateOpen(const NoteTx& n, const std::vector<NoteTx>& waiting) {
    if (n.kind == NoteKind::Issue) return false;
    for (const auto& w : waiting)
        if (&w != &n && ((w.kind == NoteKind::Issue && noteId(w) == n.note) || (w.kind == NoteKind::Endorse && w.note == n.note)))
            return true;
    return false;
}

bool Engine::checkNoteForm(const NoteTx& n, std::string& error) const {
    if (n.version != kVersion1 && n.version != 2 && n.version != 3) { error = "unsupported note version"; return false; }
    if (n.account_lien && n.kind != NoteKind::Issue) { error = "only an issue carries an account lien"; return false; }
    const bool lien = n.lien_ring != 0;
    if (n.version == kVersion1 && (lien || n.lien_grace != 0)) { error = "a lien needs note version 2"; return false; }
    if (lien && n.kind != NoteKind::Issue && n.kind != NoteKind::Claim && n.kind != NoteKind::Bid) {
        error = "only an issue, a claim or a bid names a ring";
        return false;
    }
    if (n.kind == NoteKind::Bid && n.version < 3) { error = "a bid needs note version 3"; return false; }
    // Ring mortgages, part 2: a version 3 pledge has a grace of at least 30 days (policy lien_min_grace).
    if (n.kind == NoteKind::Issue && lien && n.version >= 3 && n.lien_grace < policy_.lien_min_grace) {
        error = "a ring mortgage's grace is at least " + std::to_string(policy_.lien_min_grace) + " blocks";
        return false;
    }
    if (n.kind == NoteKind::Issue && lien != (n.lien_grace != 0)) { error = "a lien needs a grace of at least one block"; return false; }
    if (n.kind != NoteKind::Issue && n.lien_grace != 0) { error = "only an issue sets a grace"; return false; }
    if (n.lien_grace > kBlocksPerYear) { error = "lien grace above a year"; return false; }
    if (n.network_id != policy_.network_id) { error = "wrong network"; return false; }
    if (n.signer.empty()) { error = "missing signer"; return false; }
    if (n.nonce == 0) { error = "nonces start at 1"; return false; }
    if (n.fee < Amount::fromRaw(parameter(Param::MinFee))) { error = "fee below minimum"; return false; }
    if (!ledger_.isMainPrime(n.fee_asset)) { error = "unknown fee asset"; return false; }
    for (std::size_t i = 0; i < n.money.size(); ++i) {
        if (i > 0 && !(n.money[i - 1].asset < n.money[i].asset)) { error = "money must be in strictly increasing asset order"; return false; }
        if (n.money[i].amount == Amount{}) { error = "empty amount"; return false; }
        if (!ledger_.isMainPrime(n.money[i].asset)) { error = "unknown asset " + n.money[i].asset.get_str(); return false; }
    }
    const auto money = moneyTotal(n.money);
    if (!money || (money->raw() >> 100)) { error = "amount overflow"; return false; }
    const bool priced = !n.money.empty();
    if (n.kind != NoteKind::Endorse && n.paid != Amount{}) { error = "only an endorsement states what was paid"; return false; }
    switch (n.kind) {
    case NoteKind::Issue: {
        if (n.note != Hash256{}) { error = "an issue names no note"; return false; }
        if (n.schedule.empty() || n.schedule.size() > kMaxNoteSchedule) { error = "a note has 1 to 600 payments"; return false; }
        for (std::size_t i = 0; i < n.schedule.size(); ++i) {
            if (n.schedule[i].amount == Amount{}) { error = "empty payment"; return false; }
            if (i > 0 && n.schedule[i].height <= n.schedule[i - 1].height) { error = "payment heights must increase"; return false; }
        }
        const auto total = noteTotal(n.schedule);
        if (!total || (total->raw() >> 100)) { error = "note total overflow"; return false; }
        if (n.holder.empty()) { error = "missing holder"; return false; }
        if (n.recourse) { error = "recourse is for endorsements"; return false; }
        break;
    }
    case NoteKind::Endorse:
        if (n.note == Hash256{}) { error = "missing note"; return false; }
        if (!n.schedule.empty()) { error = "an endorsement carries no schedule"; return false; }
        if (n.holder.empty() || n.holder == n.signer) { error = "endorse to another holder"; return false; }
        break;
    case NoteKind::Pay:
        if (n.note == Hash256{}) { error = "missing note"; return false; }
        if (!n.schedule.empty() || !n.holder.empty() || n.recourse) { error = "a payment names only the note and the money"; return false; }
        if (!priced) { error = "a payment needs money"; return false; }
        break;
    case NoteKind::Claim:  // the holder, on a ring the note is secured by
        if (n.note == Hash256{} || !lien) { error = "a claim names the note and its ring"; return false; }
        if (!n.schedule.empty() || !n.holder.empty() || n.recourse || priced) { error = "a claim names only the note and the ring"; return false; }
        break;
    case NoteKind::Bid:  // anyone, at a ring auction: the bid's primes are locked until outbid or the end
        if (n.note == Hash256{} || !lien) { error = "a bid names the note and its ring"; return false; }
        if (!n.schedule.empty() || !n.holder.empty() || n.recourse) { error = "a bid names only the note, the ring and the money"; return false; }
        if (!priced) { error = "a bid needs money"; return false; }
        break;
    default:
        error = "unknown note kind";
        return false;
    }
    const bool holder_signs = priced && n.kind != NoteKind::Pay && n.kind != NoteKind::Bid;
    if (holder_signs && n.holder == n.signer) { error = "a priced note needs a holder other than the signer"; return false; }
    if (!holder_signs && (!n.holder_key.empty() || !n.holder_signature.empty())) { error = "no holder signature expected"; return false; }
    const Bytes payload = noteSigningPayload(n);
    if (!checkSigned(payload, n.signer, n.public_key, n.signature, error)) return false;
    if (holder_signs && !checkSigned(payload, n.holder, n.holder_key, n.holder_signature, error)) {
        error = "holder: " + error;
        return false;
    }
    return true;
}

bool Engine::submitNote(const NoteTx& n, std::string& error) {
    if (!roomFor(pending_notes_, kWaitNotes, drops_.notes, n, false, error)) return false;  // full, and it pays no more: before the signature
    if (!checkNoteForm(n, error)) return false;
    if (n.nonce <= nonce(n.signer)) { error = "nonce already used"; return false; }
    if (!noteStateOpen(n, pending_notes_) && !checkNoteState(n, height_ + 1, error)) return false;
    if (!canPay(n.signer, n.fee_asset, n.fee)) { error = "the fee holding cannot pay the fee"; return false; }
    if (!admitWaiting(kWaitNotes, n.signer, n.nonce, encode(n), error,
                      [&] { return roomFor(pending_notes_, kWaitNotes, drops_.notes, n, true, error); })) return false;
    pending_notes_.push_back(n);
    return true;
}

void Engine::restoreOwner(std::uint64_t ring, const Address& owner, std::uint64_t h) {
    std::string error;
    if (registry_.ring(ring)->payees.back().second == owner) return;
    reportPayeeMove(ring, owner);
    if (!registry_.setPayee(ring, h, owner, error) || !ledger_.setPayee(ring, h, owner, error))
        throw std::logic_error("lien owner payee: " + error);
}

// The rules on the note table, the liens and the rings, for a block at height h: used at inclusion, and at
// submission so a transaction that cannot succeed is refused with its reason instead of waiting in the
// mempool (the unsecured-default test, 2026-12-13). Nonce and balances are checked at inclusion only.
bool Engine::checkNoteState(const NoteTx& n, std::uint64_t h, std::string& error) const {
    const Hash256 id = n.kind == NoteKind::Issue ? noteId(n) : n.note;
    const auto it = notes_.find(id);
    const Amount money = *moneyTotal(n.money);
    // Account liens: an arrested signer may only pay its overdue account-lien notes (or claim a ring as a
    // holder, which moves nothing away); an arrested holder cannot pay a price.
    if (arrested(n.signer) && n.kind != NoteKind::Claim &&
        !(n.kind == NoteKind::Pay && it != notes_.end() && account_liens_.count(id) && it->second.issuer == n.signer &&
          noteOverdue(it->second, h - 1))) {
        error = arrestText(n.signer);
        return false;
    }
    if (!n.money.empty() && n.kind != NoteKind::Pay && arrested(n.holder)) { error = "holder: " + arrestText(n.holder); return false; }
    switch (n.kind) {
    case NoteKind::Issue:
        if (it != notes_.end()) { error = "note already issued"; return false; }
        if (n.account_lien) {
            std::size_t open = 0;
            for (const auto& a : account_liens_)
                if (const auto x = notes_.find(a); x != notes_.end() && x->second.issuer == n.signer) ++open;
            if (open >= kMaxAccountLiens) { error = "an address gives at most 8 open account liens"; return false; }
        }
        if (n.schedule.front().height <= h) { error = "the first payment must fall after the issuing block"; return false; }
        break;
    case NoteKind::Endorse:
        if (it == notes_.end()) { error = "unknown or paid note"; return false; }
        if (it->second.holder != n.signer) { error = "only the holder endorses a note"; return false; }
        if (it->second.paid != n.paid) { error = "the note was paid since the endorsement was signed"; return false; }
        if (notePledged(banks_, id)) { error = "the note is pledged to the Fed fund"; return false; }
        for (const auto& [ring, x] : auctions_)
            if (x.note == id) { error = "the note's ring is at auction"; return false; }
        break;
    case NoteKind::Pay:
        if (it == notes_.end()) { error = "unknown or paid note"; return false; }
        if (noteOutstanding(it->second) < money) { error = "payment exceeds what is still owed"; return false; }
        break;
    case NoteKind::Claim:
        if (it == notes_.end()) { error = "unknown or paid note"; return false; }
        if (it->second.holder != n.signer) { error = "only the holder claims"; return false; }
        if (const auto l = liens_.find(n.lien_ring); l == liens_.end() || l->second.note != id) {
            error = "the note holds no lien on that ring";
            return false;
        }
        if (!noteOverdue(it->second, h - 1)) { error = "nothing is overdue"; return false; }
        if (auctions_.count(n.lien_ring)) { error = "the ring is already at auction"; return false; }
        break;
    case NoteKind::Bid: {
        const auto x = auctions_.find(n.lien_ring);
        if (x == auctions_.end() || x->second.note != id) { error = "no auction of that ring for that note"; return false; }
        if (h >= x->second.end) { error = "the auction has ended"; return false; }  // its last block takes no bids
        const Amount bid = n.signer == x->second.lender ? *money.add(x->second.debt) : money;  // the lender bids on its credit
        if (!(x->second.best_amount < bid)) { error = "a bid must be above the best bid, " + x->second.best_amount.str(); return false; }
        break;
    }
    }
    if (n.kind == NoteKind::Issue && n.lien_ring != 0) {  // ring mortgages: the issuer pledges a ring it is payee of
        const RingEntry* r = registry_.ring(n.lien_ring);
        if (!r) { error = "unknown ring"; return false; }
        if (r->payees.back().second != n.signer) { error = "only the ring's payee pledges it"; return false; }
        if (liens_.count(n.lien_ring)) { error = "the ring is already pledged"; return false; }
        if (diverted_.count(n.lien_ring)) { error = "the ring's income goes to a creditor (account lien)"; return false; }
    }
    return true;
}

bool Engine::applyNote(const NoteTx& n, std::string& error) {
    const Cause cause(*this, static_cast<MoneyCause>(30 + static_cast<int>(n.kind)));
    const std::uint64_t h = height_ + 1;  // the block being sealed
    if (n.nonce != nonce(n.signer) + 1) { error = "nonce out of order"; return false; }
    if (!checkNoteState(n, h, error)) return false;
    const Hash256 id = n.kind == NoteKind::Issue ? noteId(n) : n.note;
    const auto it = notes_.find(id);
    const Amount money = *moneyTotal(n.money);
    // Who pays the money, and to whom: a price goes from the holder to the signer; a payment from the
    // signer to the note's holder at this block.
    const Address payer = n.kind == NoteKind::Pay || n.kind == NoteKind::Bid ? n.signer : n.holder;
    const Address payee = n.kind == NoteKind::Pay   ? it->second.holder
                          : n.kind == NoteKind::Bid ? auctionEscrowAddress()
                                                    : n.signer;
    const AssetId fee_x = AssetId::main(n.fee_asset);
    // Balances, all before any change: the signer's fee and, if the signer pays, its money too.
    std::map<AssetId, Amount> need_signer, need_payer;
    need_signer[fee_x] = n.fee;
    for (const auto& m : n.money) {
        auto& slot = payer == n.signer ? need_signer[AssetId::main(m.asset)] : need_payer[AssetId::main(m.asset)];
        const auto sum = slot.add(m.amount);
        if (!sum) { error = "amount overflow"; return false; }
        slot = *sum;
    }
    for (const auto& [x, amount] : need_signer)
        if (ledger_.owned(x, n.signer) < amount) { error = "insufficient balance in asset " + x.str(); return false; }
    for (const auto& [x, amount] : need_payer)
        if (ledger_.owned(x, payer) < amount) { error = "holder: insufficient balance in asset " + x.str(); return false; }
    // Keys (the form check matched each to its address, so registering cannot fail).
    if (!n.public_key.empty() && !registerKey(n.signer, n.public_key, error)) throw std::logic_error("note key: " + error);
    if (!n.holder_key.empty() && !registerKey(n.holder, n.holder_key, error)) throw std::logic_error("holder key: " + error);

    // Money and fee.
    const Hash256 item = sha3(encode(n));
    std::vector<AssetLedger::Credit> credits;
    for (const auto& m : n.money) credits.push_back({AssetId::main(m.asset), payee, m.amount});
    if (policy_.report_changes) {
        for (const auto& c : credits) {
            noteChange(BalanceChange::Kind::Sent, payer, c.asset, true, c.amount, item);
            noteChange(BalanceChange::Kind::Received, c.receiver, c.asset, false, c.amount, item);
        }
        noteChange(BalanceChange::Kind::Fee, n.signer, fee_x, true, n.fee, item);
    }
    auto debitsOf = [](const std::map<AssetId, Amount>& need) {
        std::vector<std::pair<AssetId, Amount>> out;
        for (const auto& [x, a] : need)
            if (a != Amount{}) out.emplace_back(x, a);
        return out;
    };
    std::vector<AssetLedger::Credit> signer_credits, payer_credits;
    (payer == n.signer ? signer_credits : payer_credits) = credits;
    std::vector<AssetId> touched;
    if (!payer_credits.empty()) {
        const SpendRefusal r = ledger_.spend(payer, debitsOf(need_payer), payer_credits, fee_x, Amount{}, h);
        if (r != SpendRefusal::None) throw std::logic_error(std::string("ledger refused a checked note price: ") + refusalText(r));
        for (const auto& [x, a] : need_payer) touched.push_back(x);
    }
    const SpendRefusal r = ledger_.spend(n.signer, debitsOf(need_signer), signer_credits, fee_x, n.fee, h);
    if (r != SpendRefusal::None) throw std::logic_error(std::string("ledger refused a checked note transaction: ") + refusalText(r));
    for (const auto& [x, a] : need_signer) touched.push_back(x);
    setNonce(n.signer, n.nonce);

    // The note.
    finance_root_cache_.reset();
    switch (n.kind) {
    case NoteKind::Issue: {
        notes_.emplace(id, Note{n.signer, n.holder, n.schedule, Amount{}, h, {}});
        // The interbank rate (the founder, 2026-12-07): a priced note from one bank's address to another's
        // is a sample of the yearly rate it implies; the chain keeps the latest kInterbankSamples.
        const auto from = bankRoleOf(banks_, n.signer), to = bankRoleOf(banks_, n.holder);
        if (!n.money.empty() && from && to && from->first != to->first &&
            !sharesOwner(banks_.banks.at(from->first), banks_.banks.at(to->first))) {  // banks of one owner: no sample
            // Bank drill 2026-12-15, fix 3: annualized before rounding (short notes counted as 0%).
            const u128 end = n.schedule.back().height;  // end > h: checked
            const std::uint64_t yearly = interbankSample(*noteTotal(n.schedule), money, static_cast<std::uint64_t>(end - h));
            banks_.interbank.push_back(yearly);
            if (banks_.interbank.size() > kInterbankSamples) banks_.interbank.erase(banks_.interbank.begin());
        }
        break;
    }
    case NoteKind::Endorse:
        it->second.holder = n.holder;
        if (n.recourse) it->second.recourse.push_back(n.signer);
        break;
    case NoteKind::Pay:
        it->second.paid = *it->second.paid.add(money);
        notePaid(id, h);
        break;
    case NoteKind::Claim: {
        // Ring mortgages (the founder, 2026-12-05). A payment overdue: the income goes to the holder until the
        // borrower catches up. Still unpaid `grace` blocks after it fell due: the holder takes the ring, the
        // lien ends, and the note is settled by the ring (it leaves the table).
        const auto l = liens_.find(n.lien_ring);
        const auto due = noteNextPayment(it->second);  // overdue, so not nullopt
        const bool foreclose = due && h > due->height + l->second.grace;
        if (registry_.ring(n.lien_ring)->payees.back().second != n.signer) {
            reportPayeeMove(n.lien_ring, n.signer);
            if (!registry_.setPayee(n.lien_ring, h, n.signer, error)) throw std::logic_error("claim payee: " + error);
            if (!ledger_.setPayee(n.lien_ring, h, n.signer, error)) throw std::logic_error("claim payee: " + error);
        }
        if (foreclose && auction_liens_.count(n.lien_ring)) {  // part 2: an auction, with the lender's credit bid
            const Amount debt = noteOutstanding(it->second);
            auctions_.emplace(n.lien_ring, RingAuction{id, n.signer, l->second.owner, debt, h + policy_.auction_blocks, n.signer, debt, {}});
        } else if (foreclose) {  // part 1 (version 2 liens): the holder keeps the ring
            liens_.erase(l);
            notes_.erase(it);
        }
        break;
    }
    case NoteKind::Bid: {  // the primes are at the escrow; the bid it beats is returned
        auto& x = auctions_.at(n.lien_ring);
        if (!x.cash.empty()) moveEscrow(x.cash, x.best, Amount::fromRaw(~static_cast<u128>(0) >> 28), item, nullptr);
        x.best = n.signer;
        x.best_amount = n.signer == x.lender ? *money.add(x.debt) : money;
        x.cash = n.money;
        break;
    }
    }
    if (n.kind == NoteKind::Issue && n.lien_ring != 0) {
        liens_.emplace(n.lien_ring, RingLien{id, n.lien_grace, n.signer});
        if (n.version >= 3) auction_liens_.insert(n.lien_ring);
    }
    if (n.kind == NoteKind::Issue && n.account_lien) account_liens_.insert(id);
    return true;
}

// After a note's paid amount grew (a payment, a sweep, ring income counted toward it). Paid in full: it
// leaves the table and its ring lien ends (its account lien ends at the block's end). Caught up: a ring
// mortgage gives the income back to the owner.
void Engine::notePaid(const Hash256& id, std::uint64_t h) {
    finance_root_cache_.reset();
    const auto it = notes_.find(id);
    if (it == notes_.end()) return;
    if (noteOutstanding(it->second) == Amount{}) {
        for (auto l = liens_.begin(); l != liens_.end(); ++l)
            if (l->second.note == id) {
                if (const auto x = auctions_.find(l->first); x != auctions_.end()) {  // repaid at auction: the bid goes back
                    if (!x->second.cash.empty())
                        moveEscrow(x->second.cash, x->second.best, Amount::fromRaw(~static_cast<u128>(0) >> 28), id, nullptr);
                    auctions_.erase(x);
                }
                if (auction_liens_.erase(l->first)) {  // part 2: the owner gets the income back later (restoreLenders)
                    if (registry_.ring(l->first)->payees.back().second != l->second.owner)
                        diverted_[l->first] = RingDiversion{Hash256{}, l->second.owner};
                } else {
                    restoreOwner(l->first, l->second.owner, h);
                }
                liens_.erase(l);
                break;
            }
        notes_.erase(it);
    } else if (!noteOverdue(it->second, height_)) {
        for (const auto& [ring, l] : liens_)
            if (l.note == id && !auction_liens_.count(ring)) restoreOwner(ring, l.owner, h);
    }
}

// Ring mortgages, part 2: a lender who took a ring's income gives it back once nothing is overdue; done only at
// a ring batch before its rows, or at the end of a block without rows, so the rows of a block are never moved
// after their founder share was counted toward the note.
void Engine::restoreLenders(std::uint64_t h) {
    for (const auto ring : auction_liens_) {
        const RingLien& l = liens_.at(ring);
        const auto nt = notes_.find(l.note);
        if (nt == notes_.end() || auctions_.count(ring) || noteOverdue(nt->second, height_)) continue;
        if (registry_.ring(ring)->payees.back().second != l.owner) setRingPayee(ring, h, l.owner, "lender gives the income back");
    }
}

void Engine::setRingPayee(std::uint64_t ring, std::uint64_t h, const Address& payee, const char* what) {
    std::string error;
    if (registry_.ring(ring)->payees.back().second == payee) return;
    reportPayeeMove(ring, payee);
    if (!registry_.setPayee(ring, h, payee, error) || !ledger_.setPayee(ring, h, payee, error))
        throw std::logic_error(std::string(what) + ": " + error);
}

// ---------------------------------------------------------------- ring auctions (2026-12-13)

// Up to `limit` of the locked `cash`, from the auction escrow to `to`, in the order of the cash; what is left
// goes to `rest` (when given).
void Engine::moveEscrow(const std::vector<NoteMoney>& cash, const Address& to, Amount limit, const Hash256& item,
                        std::vector<NoteMoney>* rest) {
    const std::uint64_t h = height_ + 1;
    const Address escrow = auctionEscrowAddress();
    for (const auto& m : cash) {
        const Amount take = m.amount < limit ? m.amount : limit;
        if (take != Amount{}) {
            const AssetId x = AssetId::main(m.asset);
            if (policy_.report_changes) {
                noteChange(BalanceChange::Kind::Sent, escrow, x, true, take, item);
                noteChange(BalanceChange::Kind::Received, to, x, false, take, item);
            }
            const SpendRefusal r = ledger_.spend(escrow, {{x, take}}, {{x, to, take}}, x, Amount{}, h);
            if (r != SpendRefusal::None) throw std::logic_error(std::string("auction escrow: ") + refusalText(r));
            limit = *limit.sub(take);
        }
        if (rest && take != m.amount) rest->push_back(NoteMoney{m.asset, *m.amount.sub(take)});
    }
}

// Auctions ending in this block (end <= h). At a ring batch, before its rows (`settle` false): only the ring's
// payee becomes the winner, so the rows of h pay the new owner. At the block's end (`settle` true): the money.
// The lender's credit bid stands: the lender takes the ring and the debt is cancelled (cash it bid above the
// debt goes to the owner). Another bid wins: the lender is paid what is still owed, the owner the surplus.
// Either way the lien ends; a note not paid in full stays open, unsecured.
void Engine::auctionStep() {
    const Cause cause(*this, MoneyCause::NoteAuction);
    const std::uint64_t h = height_ + 1;
    for (auto x = auctions_.begin(); x != auctions_.end();) {
        if (x->second.end > h) { ++x; continue; }
        const std::uint64_t ring = x->first;
        const RingAuction a = x->second;
        x = auctions_.erase(x);
        const Amount all = Amount::fromRaw(~static_cast<u128>(0) >> 28);
        setRingPayee(ring, h, a.best, "auction");
        liens_.erase(ring);
        auction_liens_.erase(ring);
        const auto note = notes_.find(a.note);
        if (a.best == a.lender) {
            if (!a.cash.empty()) moveEscrow(a.cash, a.owner, all, a.note, nullptr);
            if (note != notes_.end()) notes_.erase(note);  // settled by the ring
        } else {
            const Amount owed = note != notes_.end() ? noteOutstanding(note->second) : Amount{};
            std::vector<NoteMoney> rest;
            moveEscrow(a.cash, a.lender, owed, a.note, &rest);
            if (!rest.empty()) moveEscrow(rest, a.owner, all, a.note, nullptr);
            if (note != notes_.end()) {
                note->second.paid = *note->second.paid.add(a.best_amount < owed ? a.best_amount : owed);
                notePaid(a.note, h);
            }
        }
        finance_root_cache_.reset();
    }
}

// ---------------------------------------------------------------- account liens (2026-12-13)

std::vector<Hash256> Engine::overdueAccountLiens(const Address& a) const {
    std::vector<std::pair<std::uint64_t, Hash256>> found;
    for (const auto& id : account_liens_)
        if (const auto it = notes_.find(id); it != notes_.end() && it->second.issuer == a && it->second.holder != a &&
                                             noteOverdue(it->second, height_))
            found.emplace_back(it->second.issued, id);
    std::sort(found.begin(), found.end());
    std::vector<Hash256> out;
    for (const auto& f : found) out.push_back(f.second);
    return out;
}

bool Engine::arrested(const Address& a) const {
    if (a.empty()) return false;
    for (const auto& id : account_liens_)
        if (const auto it = notes_.find(id); it != notes_.end() && it->second.issuer == a && it->second.holder != a &&
                                             noteOverdue(it->second, height_))
            return true;
    return false;
}

std::string Engine::arrestText(const Address& a) const {
    Amount overdue;
    for (const auto& id : overdueAccountLiens(a)) overdue = *overdue.add(noteOverdueAmount(notes_.at(id), height_));
    return "the address is arrested (account lien): " + overdue.str() +
           " units overdue; it can only pay its overdue account-lien notes";
}

// Rings `rings` (those with rows about to be recorded at h, start = true; or every diverted ring at a block's
// end, start = false): the income of a ring whose payee is arrested goes to the holder of the payee's oldest
// overdue account-lien note; once nothing is overdue, back to the payee. A ring mortgage comes first: a
// pledged ring is left to its lien. At a block's end only existing diversions are ended or moved.
void Engine::updateDiversions(std::uint64_t h, const std::set<std::uint64_t>& rings, bool start) {
    for (const std::uint64_t ring : rings) {
        if (liens_.count(ring) || !registry_.ring(ring)) continue;
        const auto d = diverted_.find(ring);
        if (!start && d == diverted_.end()) continue;
        const Address owner = d != diverted_.end() ? d->second.owner : registry_.ring(ring)->payees.back().second;
        const auto overdue = overdueAccountLiens(owner);
        if (!overdue.empty()) {
            const Address& holder = notes_.at(overdue.front()).holder;
            if (holder == owner) continue;  // its own note: nothing to divert
            setRingPayee(ring, h, holder, "account lien payee");
            diverted_[ring] = RingDiversion{overdue.front(), owner};
            finance_root_cache_.reset();
        } else if (d != diverted_.end()) {
            setRingPayee(ring, h, owner, "account lien release");
            diverted_.erase(d);
            finance_root_cache_.reset();
        }
    }
}

// The end of every block: account liens of notes that left the table end; each arrested address's balances
// go to the holders of its overdue account-lien notes, oldest note first, up to what is overdue on each:
// main-chain primes, then ring primes, smallest prime first, at face value (all micro-units have equal
// value), at most kMaxSweepMoves assets per address per block. Then diversions whose arrest ended are undone
// (unless this block recorded ring rows: then at the next batch, before its rows).
void Engine::accountLienStep() {
    const Cause cause(*this, MoneyCause::AccountLien);
    if (account_liens_.empty() && diverted_.empty() && auction_liens_.empty()) return;
    const std::uint64_t h = height_ + 1;
    auto endPaid = [&] {  // notes that left the table (paid, foreclosed): their account liens end
        for (auto it = account_liens_.begin(); it != account_liens_.end();)
            if (!notes_.count(*it)) {
                it = account_liens_.erase(it);
                finance_root_cache_.reset();
            } else {
                ++it;
            }
    };
    endPaid();
    std::set<Address> debtors;
    for (const auto& id : account_liens_) debtors.insert(notes_.at(id).issuer);
    for (const auto& a : debtors) {
        const auto overdue = overdueAccountLiens(a);
        if (overdue.empty()) continue;
        std::vector<AssetId> held = ledger_.heldBy(a);
        std::stable_sort(held.begin(), held.end(), [](const AssetId& x, const AssetId& y) {
            if (x.isMain() != y.isMain()) return x.isMain();
            if (x.q != y.q) return x.q < y.q;
            return std::make_pair(x.ring, x.i) < std::make_pair(y.ring, y.i);
        });
        std::size_t k = 0, moves = 0;
        for (const auto& id : overdue) {
            const auto it = notes_.find(id);
            if (it == notes_.end()) continue;
            Amount need = noteOverdueAmount(it->second, height_);
            const Address holder = it->second.holder;
            while (need != Amount{} && k < held.size() && moves < kMaxSweepMoves) {
                const AssetId x = held[k];
                const Amount have = ledger_.owned(x, a);
                if (have == Amount{}) { ++k; continue; }
                const Amount take = have < need ? have : need;
                if (policy_.report_changes) {
                    noteChange(BalanceChange::Kind::Sent, a, x, true, take, id);
                    noteChange(BalanceChange::Kind::Received, holder, x, false, take, id);
                }
                const SpendRefusal r = ledger_.spend(a, {{x, take}}, {{x, holder, take}}, x, Amount{}, h);
                if (r != SpendRefusal::None) throw std::logic_error(std::string("account lien sweep: ") + refusalText(r));
                it->second.paid = *it->second.paid.add(take);
                need = *need.sub(take);
                ++moves;
                if (take == have) ++k;
            }
            notePaid(id, h);
        }
    }
    endPaid();
    if (last_ring_batch_ != h) restoreLenders(h);
    if (last_ring_batch_ != h && !diverted_.empty()) {
        std::set<std::uint64_t> rings;
        for (const auto& [ring, d] : diverted_) rings.insert(ring);
        updateDiversions(h, rings, /*start=*/false);
    }
}

}  // namespace primechain::next
