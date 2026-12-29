#pragma once
// Ring mathematics for cubic rings (certificate type 2). Pure functions: no engine state.
// Specification: docs/degree-sheets.md (degree 3). Reference: experiments/degrees/degree.py,
// which checks the same things for any degree in Python.
//
// A cubic ring is named by its reduced binary cubic form (a, b, c, d) (Delone-Faddeev; the
// reduction conditions are Belabas's, as in experiments/degrees/forms.py). The multiplication
// table on the basis 1, w, t is derived from the form,
//     w t = -a d,   w^2 = -a c + b w - a t,   t^2 = -b d + d w - c t,
// so nothing in the table has to be trusted. Elements are c0 + c1 w + c2 t with signed integers.
//
// The certificate shows:
//   1. the form is reduced, so it is the ring's only name;
//   2. the form has no rational root, so the ring lies in a field (a prime w with no root of the
//      form mod w is found by the checker itself, below 1000);
//   3. the ring is the full ring of integers: Pohst-Zassenhaus at every p with p^2 dividing D,
//      from the factorization of |D| the certificate carries;
//   4. every prime ideal of norm at most the Minkowski bound is principal: a generator for each,
//      except the inert ones (pO itself). Then the ring is a PID.
// The signature follows from the sign of D: D > 0 is totally real (two fundamental units),
// D < 0 has one real and one pair of complex embeddings (one fundamental unit).
#include "primechain_next/rings.hpp"

#include <array>
#include <string>
#include <utility>
#include <vector>

namespace primechain::next {

constexpr std::uint64_t kCubicCertificateType = 2;

struct CubicForm {
    Integer a, b, c, d;
    bool operator==(const CubicForm&) const = default;
};

// CubicElement (c0 + c1 w + c2 t) and CubicRowType are in rings.hpp.

struct CubicGenerator {  // a generator of one prime ideal above p, of norm p^f <= M_K, f < 3
    Integer p;
    CubicElement g;
    bool operator==(const CubicGenerator&) const = default;
};

struct CubicCertificate {
    std::uint64_t version{kVersion1};
    CubicForm form;                                         // the ring's identity
    std::vector<std::pair<Integer, std::uint64_t>> factors; // |D| = prod p^e, increasing p
    std::vector<CubicGenerator> generators;                 // by increasing p
    std::vector<CubicElement> units;                        // 2 if D > 0, 1 if D < 0
    bool operator==(const CubicCertificate&) const = default;
};

// The form and its ring.
Integer cubicDiscriminant(const CubicForm& f);
bool isReducedCubicForm(const CubicForm& f);
// A prime w below 1000, not dividing a, modulo which the form has no root; 0 if there is none
// (then the checker cannot show the ring lies in a field, and refuses it).
unsigned long cubicInertWitness(const CubicForm& f);
CubicElement cubicMul(const CubicForm& f, const CubicElement& x, const CubicElement& y);
Integer cubicNorm(const CubicForm& f, const CubicElement& x);
// Pohst-Zassenhaus: is the ring maximal at p? (Needed only where p^2 divides D.)
bool cubicMaximalAt(const CubicForm& f, const Integer& p);
// Residue degrees of the prime ideals above p, ascending, one entry per prime ideal.
std::vector<unsigned> cubicResidueDegrees(const CubicForm& f, const Integer& p);
// f if x generates a prime ideal above p of norm p^f, else 0.
unsigned cubicPrimeDegree(const CubicForm& f, const CubicElement& x, const Integer& p);
// Is the Minkowski bound M_K below x? Exact: integers for D > 0, an enclosure of pi^2 for D < 0.
bool cubicMinkowskiBelow(const Integer& d, const Integer& x);

// R4: ring ID = hash(type || degree || identity).
Hash256 cubicRingId(const CubicForm& f);

// Full check of a certificate against the frontier F. `primes`: the chain's primes in order, at
// least up to the Minkowski bound.
bool verifyCubicCertificate(const CubicCertificate& cert, const Integer& frontier, const std::vector<Integer>& primes,
                            const PrimeOracle& is_prime, const CertificateLimits& limits, std::string& error);

// One mined row: a generator for every prime ideal of norm q (q a main-chain prime). On success
// `out` holds each prime's label (the values of 1, w, t mod q under O -> O/P = F_q, so the first
// is 1) and its ramification index, sorted by label.
struct CubicRowPrime {
    std::array<Integer, 3> label;
    unsigned e{1};
    bool operator==(const CubicRowPrime&) const = default;
};
bool checkCubicRow(const CubicForm& f, const Integer& q, const std::vector<CubicElement>& generators,
                   std::vector<CubicRowPrime>& out, std::string& error);

// ---------------------------------------------------------------- rows on the wire (stage 3)
// How q splits, from the residue degrees (sum of e f is 3):
//   Inert      one prime of norm q^3          no prime of norm q, nothing paid
//   Split      three primes of norm q          2 generators recorded, the third derived
//   Partial    norms q and q^2                 1 generator (the prime of norm q)
//   Ramified2  P^2 Q, both of norm q           1 generator (P, e = 2), Q derived
//   Ramified3  P^3                             1 generator
// When every prime above q has norm q, the generators multiply (with their exponents) to q times a
// unit, so the last one is q divided by the product of the others. Recorded generators are canonical:
// in a split row the two smallest labels in increasing order (the derived prime has the largest);
// in a P^2 Q row the generator of P.
CubicRowType cubicRowType(const CubicForm& f, const Integer& q);
std::size_t cubicRecordedGenerators(CubicRowType t);  // 0, 2, 1, 1, 1

// The primes of one recorded row: checks the recorded generators, derives the omitted one, and
// returns every prime of norm q with its label and e, in asset order: larger e first, then by label
// (so a P^2 Q row lists P first, and a row's e follow from its type alone).
bool expandCubicRow(const CubicForm& f, const Integer& q, CubicRowType t, const std::vector<CubicElement>& recorded,
                    std::vector<CubicRowPrime>& out, std::string& error);

struct CubicSegment {  // one mined segment (R7), as signed by the miner
    std::uint64_t version{kVersion1};
    Hash256 ring_id{};
    Integer start;                         // first main-chain prime of the segment
    std::vector<CubicRowType> rows;        // one per main-chain prime from `start`, in order
    std::vector<CubicElement> generators;  // the recorded generators of the paid rows, in order
    bool operator==(const CubicSegment&) const = default;
};

struct CubicRingPrime {  // a new asset (ring number, q, i): i in asset order (larger e first, then label)
    std::uint64_t ring{0};
    Integer q;
    std::uint32_t i{0};
    std::uint32_t e{1};
    std::array<Integer, 2> label;  // the images of w and t in F_q (the image of 1 is 1)
    bool operator==(const CubicRingPrime&) const = default;
};

// Canonical encodings (versioned, strict, bounded), as for degree 2. Signed integers: one sign byte
// (0 or 1, never 1 for zero), then the magnitude. Row types: 4 bits each, two to a byte, the unused
// half of a last byte zero.
Bytes encode(const CubicCertificate& cert);
bool decode(const Bytes& data, CubicCertificate& out, const CertificateLimits& limits, std::string& error);
void encodeCubicSegmentBody(Writer& w, const CubicSegment& segment);
bool decodeCubicSegmentBody(Reader& r, CubicSegment& out, const SegmentLimits& limits, std::string& error);
Bytes encode(const CubicSegment& segment);
bool decode(const Bytes& data, CubicSegment& out, const SegmentLimits& limits, std::size_t max_integer_bytes,
            std::string& error);

// Mining (not consensus code): the type of row q and its recorded generators, ready for a segment.
// Uses the certificate's generators to clear small primes; checked with expandCubicRow before return.
bool cubicMineRow(const CubicCertificate& cert, const Integer& q, CubicRowType& type, std::vector<CubicElement>& recorded,
                  std::string& error);

// Full check of a segment of cubic ring `ring_number`, the same rule as degree 2 (R7): inert rows,
// then one or more paid rows, then the first inert row after them; it also ends at the paid_rows-th
// paid row, or, empty, after inert_rows inert rows. `primes`: the main-chain primes from the
// segment's start on, in order, up to the frontier. On success `out` holds the new ring primes.
bool checkCubicSegment(const CubicForm& f, std::uint64_t ring_number, const CubicSegment& segment,
                       const std::vector<Integer>& primes, const SegmentLimits& limits,
                       std::vector<CubicRingPrime>& out, std::string& error);

// The proposed padding rule (degree-sheets.md row 8): every coefficient of a row generator has at
// most bits(q)/3 + U + margin bits, U the sum over the units of the longest coefficient of u or
// 1/u. Not yet proven to admit every prime; measured, not enforced, until it is.
bool cubicWithinLengthCap(const CubicForm& f, const std::vector<CubicElement>& units, const Integer& q,
                          const CubicElement& g, unsigned margin_bits);

}  // namespace primechain::next
