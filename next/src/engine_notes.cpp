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
    if (n.version != kVersion1 && n.version != 2) { error = "unsupported note version"; return false; }
    const bool lien = n.lien_ring != 0;
    if (n.version == kVersion1 && (lien || n.lien_grace != 0)) { error = "a lien needs note version 2"; return false; }
    if (lien && n.kind != NoteKind::Issue && n.kind != NoteKind::Claim) { error = "only an issue or a claim names a ring"; return false; }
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
    default:
        error = "unknown note kind";
        return false;
    }
    const bool holder_signs = priced && n.kind != NoteKind::Pay;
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
    if (pending_notes_.size() >= parameter(Param::TransfersPerBlock)) {  // as transfers: at most [8] waiting
        error = "busy: the mempool holds the most notes parameter 8 allows";
        return false;
    }
    if (!checkNoteForm(n, error)) return false;
    if (n.nonce <= nonce(n.signer)) { error = "nonce already used"; return false; }
    if (!noteStateOpen(n, pending_notes_) && !checkNoteState(n, height_ + 1, error)) return false;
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
    switch (n.kind) {
    case NoteKind::Issue:
        if (it != notes_.end()) { error = "note already issued"; return false; }
        if (n.schedule.front().height <= h) { error = "the first payment must fall after the issuing block"; return false; }
        break;
    case NoteKind::Endorse:
        if (it == notes_.end()) { error = "unknown or paid note"; return false; }
        if (it->second.holder != n.signer) { error = "only the holder endorses a note"; return false; }
        if (it->second.paid != n.paid) { error = "the note was paid since the endorsement was signed"; return false; }
        if (notePledged(banks_, id)) { error = "the note is pledged to the Fed fund"; return false; }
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
        break;
    }
    if (n.kind == NoteKind::Issue && n.lien_ring != 0) {  // ring mortgages: the issuer pledges a ring it is payee of
        const RingEntry* r = registry_.ring(n.lien_ring);
        if (!r) { error = "unknown ring"; return false; }
        if (r->payees.back().second != n.signer) { error = "only the ring's payee pledges it"; return false; }
        if (liens_.count(n.lien_ring)) { error = "the ring is already pledged"; return false; }
    }
    return true;
}

bool Engine::applyNote(const NoteTx& n, std::string& error) {
    const std::uint64_t h = height_ + 1;  // the block being sealed
    if (n.nonce != nonce(n.signer) + 1) { error = "nonce out of order"; return false; }
    if (!checkNoteState(n, h, error)) return false;
    const Hash256 id = n.kind == NoteKind::Issue ? noteId(n) : n.note;
    const auto it = notes_.find(id);
    const Amount money = *moneyTotal(n.money);
    // Who pays the money, and to whom: a price goes from the holder to the signer; a payment from the
    // signer to the note's holder at this block.
    const Address payer = n.kind == NoteKind::Pay ? n.signer : n.holder;
    const Address payee = n.kind == NoteKind::Pay ? it->second.holder : n.signer;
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
            const Amount total = *noteTotal(n.schedule);
            const u128 price = money.raw(), end = n.schedule.back().height;
            u128 gain_bp = total.raw() > price ? (total.raw() - price) * 10000 / price : 0;  // both below 2^101
            gain_bp = std::min<u128>(gain_bp, 1000000);
            const u128 yearly = std::min<u128>(gain_bp * kBlocksPerYear / (end - h), 100000);  // end > h: checked
            banks_.interbank.push_back(static_cast<std::uint64_t>(yearly));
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
        if (noteOutstanding(it->second) == Amount{}) {  // paid: leaves the table, and its lien ends
            for (auto l = liens_.begin(); l != liens_.end(); ++l)
                if (l->second.note == id) {
                    restoreOwner(l->first, l->second.owner, h);
                    liens_.erase(l);
                    break;
                }
            notes_.erase(it);
        } else if (!noteOverdue(it->second, height_)) {  // caught up: the income goes back to the owner
            for (const auto& [ring, l] : liens_)
                if (l.note == id) restoreOwner(ring, l.owner, h);
        }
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
        if (foreclose) {
            liens_.erase(l);
            notes_.erase(it);
        }
        break;
    }
    }
    if (n.kind == NoteKind::Issue && n.lien_ring != 0) liens_.emplace(n.lien_ring, RingLien{id, n.lien_grace, n.signer});
    return true;
}

}  // namespace primechain::next
