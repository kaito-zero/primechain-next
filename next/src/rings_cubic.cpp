#include "primechain_next/rings_cubic.hpp"

#include "primechain_next/merkle.hpp"

#include <algorithm>
#include <numeric>
#include <cmath>
#include <complex>
#include <optional>
#include <set>
#include <stdexcept>

namespace primechain::next {
namespace {

// Ported from experiments/degrees/degree.py, function by function, for degree 3. The linear algebra
// modulo p is written for any size, so a later degree can reuse it.

constexpr std::size_t kN = 3;
constexpr unsigned long kWitnessLimit = 1000;

// pi^2 enclosed in [kPi2Low, kPi2High] / 10^30 (the same enclosure as rings.cpp).
const Integer kScale("1000000000000000000000000000000");
const Integer kPi2Low("9869604401089358618834490999876");
const Integer kPi2High("9869604401089358618834490999877");

using Vec = std::vector<Integer>;
using Mat = std::vector<Vec>;

Integer absValue(const Integer& x) { return x < 0 ? Integer(-x) : x; }
Integer md(const Integer& a, const Integer& p) {
    Integer r;
    mpz_mod(r.get_mpz_t(), a.get_mpz_t(), p.get_mpz_t());
    return r;
}
Integer invMod(const Integer& a, const Integer& p) {
    Integer r;
    if (mpz_invert(r.get_mpz_t(), a.get_mpz_t(), p.get_mpz_t()) == 0) throw std::logic_error("not invertible");
    return r;
}
std::size_t magnitudeBytes(const Integer& v) { return integerMagnitude(absValue(v)).size(); }
void signedInteger(Writer& w, const Integer& v) {
    w.u8(v < 0 ? 1 : 0);
    w.integer(absValue(v));
}
bool signedInteger(Reader& r, Integer& v) {
    std::uint8_t sign = 0;
    if (!r.u8(sign) || sign > 1 || !r.integer(v)) return false;
    if (sign == 1 && v == 0) return false;  // negative zero is not canonical
    if (sign == 1) v = -v;
    return true;
}
void element(Writer& w, const CubicElement& x) {
    for (const auto& c : x) signedInteger(w, c);
}
bool element(Reader& r, CubicElement& x) {
    for (auto& c : x)
        if (!signedInteger(r, c)) return false;
    return true;
}

// T[i][j] = coordinates of e_i e_j on 1, w, t.
struct Table {
    Vec t[kN][kN];
};

Table tableOf(const CubicForm& f) {
    Table T;
    for (std::size_t i = 0; i < kN; ++i)
        for (std::size_t j = 0; j < kN; ++j) T.t[i][j] = Vec(kN, 0);
    for (std::size_t i = 0; i < kN; ++i) {
        T.t[0][i][i] = 1;
        T.t[i][0][i] = 1;
    }
    T.t[1][1] = {-f.a * f.c, f.b, -f.a};
    T.t[1][2] = {-f.a * f.d, 0, 0};
    T.t[2][1] = T.t[1][2];
    T.t[2][2] = {-f.b * f.d, f.d, -f.c};
    return T;
}

Vec unitVec(std::size_t n, std::size_t i) {
    Vec v(n, 0);
    v[i] = 1;
    return v;
}
Vec toVec(const CubicElement& x) { return Vec(x.begin(), x.end()); }

Vec mul(const Table& T, const Vec& x, const Vec& y) {
    Vec r(kN, 0);
    for (std::size_t i = 0; i < kN; ++i) {
        if (x[i] == 0) continue;
        for (std::size_t j = 0; j < kN; ++j) {
            if (y[j] == 0) continue;
            const Integer ab = x[i] * y[j];
            for (std::size_t k = 0; k < kN; ++k) r[k] += ab * T.t[i][j][k];
        }
    }
    return r;
}
Vec mulMod(const Table& T, const Vec& x, const Vec& y, const Integer& p) {
    Vec r = mul(T, x, y);
    for (auto& v : r) v = md(v, p);
    return r;
}
Mat matrixOf(const Table& T, const Vec& x) {  // rows: x e_j
    Mat M;
    for (std::size_t j = 0; j < kN; ++j) M.push_back(mul(T, x, unitVec(kN, j)));
    return M;
}
Integer det(Mat M) {  // Bareiss, exact
    const std::size_t n = M.size();
    if (n == 0) return 1;
    Integer s = 1, pv = 1;
    for (std::size_t i = 0; i + 1 < n; ++i) {
        if (M[i][i] == 0) {
            std::size_t j = i + 1;
            while (j < n && M[j][i] == 0) ++j;
            if (j == n) return 0;
            std::swap(M[i], M[j]);
            s = -s;
        }
        for (std::size_t j = i + 1; j < n; ++j)
            for (std::size_t l = i + 1; l < n; ++l) {
                Integer v = M[j][l] * M[i][i] - M[j][i] * M[i][l];
                mpz_divexact(v.get_mpz_t(), v.get_mpz_t(), pv.get_mpz_t());
                M[j][l] = v;
            }
        pv = M[i][i];
    }
    return s * M[n - 1][n - 1];
}
Integer normOf(const Table& T, const Vec& x) { return det(matrixOf(T, x)); }

// ---- linear algebra mod p
std::size_t firstNonzero(const Vec& r) {
    for (std::size_t k = 0; k < r.size(); ++k)
        if (r[k] != 0) return k;
    return r.size();
}

Mat rref(Mat rows, const Integer& p) {  // reduced row echelon form; zero rows dropped
    Mat R;
    if (rows.empty()) return R;
    const std::size_t n = rows[0].size();
    for (auto& r : rows)
        for (auto& x : r) x = md(x, p);
    for (std::size_t c = 0; c < n && !rows.empty(); ++c) {
        std::size_t k = 0;
        while (k < rows.size() && rows[k][c] == 0) ++k;
        if (k == rows.size()) continue;
        Vec r = rows[k];
        rows.erase(rows.begin() + static_cast<std::ptrdiff_t>(k));
        const Integer v = invMod(r[c], p);
        for (auto& x : r) x = md(x * v, p);
        auto eliminate = [&](Vec& s) {
            if (s[c] == 0) return;
            const Integer sc = s[c];
            for (std::size_t t = 0; t < n; ++t) s[t] = md(s[t] - sc * r[t], p);
        };
        for (auto& s : rows) eliminate(s);
        for (auto& s : R) eliminate(s);
        R.push_back(r);
    }
    return R;
}

Mat kernel(const Mat& M, const Integer& p) {  // row vectors v with v M = 0
    Mat out;
    if (M.empty()) return out;
    const std::size_t m = M.size(), n = M[0].size();
    Mat A;
    for (std::size_t i = 0; i < m; ++i) {
        Vec r = M[i];
        const Vec e = unitVec(m, i);
        r.insert(r.end(), e.begin(), e.end());
        A.push_back(r);
    }
    for (const auto& r : rref(A, p)) {
        bool zero = true;
        for (std::size_t k = 0; k < n; ++k)
            if (r[k] != 0) { zero = false; break; }
        if (zero) out.emplace_back(r.begin() + static_cast<std::ptrdiff_t>(n), r.end());
    }
    return out;
}

Mat matmul(const Mat& A, const Mat& B, const Integer& p) {
    Mat C(A.size(), Vec(B.empty() ? 0 : B[0].size(), 0));
    for (std::size_t i = 0; i < A.size(); ++i)
        for (std::size_t j = 0; j < C[i].size(); ++j) {
            Integer s = 0;
            for (std::size_t l = 0; l < B.size(); ++l) s += A[i][l] * B[l][j];
            C[i][j] = md(s, p);
        }
    return C;
}

Vec power(const Table& T, Vec x, Integer e, const Integer& p) {
    Vec r = unitVec(kN, 0);
    for (auto& v : x) v = md(v, p);
    while (e > 0) {
        if (mpz_odd_p(e.get_mpz_t())) r = mulMod(T, r, x, p);
        x = mulMod(T, x, x, p);
        e >>= 1;
    }
    return r;
}

Mat frobenius(const Table& T, const Integer& p) {  // rows: e_i^p
    Mat F;
    for (std::size_t i = 0; i < kN; ++i) F.push_back(power(T, unitVec(kN, i), p, p));
    return F;
}

Mat radical(const Integer& p, const Mat& F) {  // kernel of x -> x^(p^k), p^k >= n
    Mat G = F;
    Integer q = p;
    while (q < static_cast<unsigned long>(kN)) {
        G = matmul(G, F, p);
        q *= p;
    }
    return kernel(G, p);
}

Mat minusIdentity(const Mat& P, const Integer& p) {
    Mat R = P;
    for (std::size_t i = 0; i < R.size(); ++i) R[i][i] = md(R[i][i] - 1, p);
    return R;
}

bool maximalAt(const Table& T, const Integer& p) {  // Pohst-Zassenhaus
    const Mat rad = radical(p, frobenius(T, p));
    if (rad.empty()) return true;
    // I = rad + pO; x/p lies in (I:I) iff x i in pI for every i in I.
    const Mat basis = rref(rad, p);
    std::vector<std::size_t> piv;
    for (const auto& r : basis) piv.push_back(firstNonzero(r));
    Mat I = basis;
    for (std::size_t k = 0; k < kN; ++k)
        if (std::find(piv.begin(), piv.end(), k) == piv.end()) {
            Vec v = unitVec(kN, k);
            v[k] = p;
            I.push_back(v);
        }
    std::vector<std::size_t> order;
    for (const auto& r : I) order.push_back(firstNonzero(r));
    // Coordinates of v in the lattice I: the rows of rad have pivot 1 and zeros at the other
    // pivots; after removing them the rest is divisible by p.
    auto coords = [&](Vec v, Vec& out) {
        out.assign(I.size(), 0);
        for (std::size_t k = 0; k < basis.size(); ++k) {
            const Integer c = v[order[k]];
            out[k] = c;
            for (std::size_t t = 0; t < kN; ++t) v[t] -= c * I[k][t];
        }
        for (std::size_t k = basis.size(); k < I.size(); ++k) {
            if (md(v[order[k]], p) != 0) return false;
            out[k] = v[order[k]] / p;
        }
        return true;
    };
    Mat M;
    for (std::size_t i = 0; i < kN; ++i) {
        Vec row;
        for (const auto& r : I) {
            Vec c;
            if (!coords(mul(T, unitVec(kN, i), r), c)) throw std::logic_error("ideal is not closed");
            for (auto& x : c) row.push_back(md(x, p));
        }
        M.push_back(row);
    }
    return kernel(M, p).empty();
}

// All partitions of m into parts, largest first.
void partitions(unsigned m, unsigned largest, std::vector<unsigned>& cur, std::vector<std::vector<unsigned>>& out) {
    if (m == 0) { out.push_back(cur); return; }
    for (unsigned f = std::min(m, largest); f >= 1; --f) {
        cur.push_back(f);
        partitions(m - f, f, cur, out);
        cur.pop_back();
    }
}

// Reduction modulo the row space of `sub` (in reduced echelon form): the coordinates at the free
// positions.
Vec reduceMod(Vec v, const Mat& sub, const std::vector<std::size_t>& piv, const std::vector<std::size_t>& free,
              const Integer& p) {
    for (std::size_t k = 0; k < sub.size(); ++k) {
        const Integer c = v[piv[k]];
        if (c == 0) continue;
        for (std::size_t t = 0; t < v.size(); ++t) v[t] = md(v[t] - c * sub[k][t], p);
    }
    Vec out;
    for (std::size_t k : free) out.push_back(md(v[k], p));
    return out;
}

void pivotsOf(const Mat& sub, std::vector<std::size_t>& piv, std::vector<std::size_t>& free) {
    piv.clear();
    free.clear();
    for (const auto& r : sub) piv.push_back(firstNonzero(r));
    for (std::size_t k = 0; k < kN; ++k)
        if (std::find(piv.begin(), piv.end(), k) == piv.end()) free.push_back(k);
}

std::vector<unsigned> residueDegrees(const Table& T, const Integer& p) {
    // On A = O/pO modulo its radical, dim ker(F^k - 1) = sum over the primes of gcd(k, f).
    const Mat F = frobenius(T, p);
    const Mat rad = rref(radical(p, F), p);
    std::vector<std::size_t> piv, free;
    pivotsOf(rad, piv, free);
    const unsigned m = static_cast<unsigned>(free.size());
    Mat G;
    for (std::size_t k : free) G.push_back(reduceMod(F[k], rad, piv, free, p));
    Mat P;
    for (unsigned i = 0; i < m; ++i) P.push_back(unitVec(m, i));
    std::vector<std::size_t> dim;
    for (unsigned k = 1; k <= m; ++k) {
        P = matmul(P, G, p);
        dim.push_back(kernel(minusIdentity(P, p), p).size());
    }
    std::vector<std::vector<unsigned>> all;
    std::vector<unsigned> cur;
    partitions(m, m, cur, all);
    for (auto fs : all) {
        bool ok = true;
        for (unsigned k = 1; k <= m && ok; ++k) {
            std::size_t s = 0;
            for (unsigned f : fs) s += std::gcd(k, f);
            ok = s == dim[k - 1];
        }
        if (ok) {
            std::sort(fs.begin(), fs.end());
            return fs;
        }
    }
    throw std::logic_error("no residue degrees fit");
}

Mat idealMod(const Table& T, const Vec& g, const Integer& p) { return rref(matrixOf(T, g), p); }  // gO + pO

unsigned primeDegree(const Table& T, const Vec& g, const Integer& p) {
    Integer N = absValue(normOf(T, g));
    unsigned f = 0;
    while (N != 0 && md(N, p) == 0) {
        N /= p;
        ++f;
    }
    if (N != 1 || f == 0) return 0;
    const Mat sub = idealMod(T, g, p);
    if (kN - sub.size() != f) return 0;  // p must lie in gO
    std::vector<std::size_t> piv, free;
    pivotsOf(sub, piv, free);
    Mat G;
    for (std::size_t k : free) G.push_back(reduceMod(power(T, unitVec(kN, k), p, p), sub, piv, free, p));
    if (rref(G, p).size() != f) return 0;  // nilpotents: O/gO is not reduced
    return kernel(minusIdentity(G, p), p).size() == 1 ? f : 0;  // fixed field F_p: O/gO is a field
}

std::optional<Vec> labelOf(const Table& T, const Vec& g, const Integer& q) {
    const Mat sub = idealMod(T, g, q);
    if (sub.size() != kN - 1) return std::nullopt;
    Mat cols(kN, Vec(sub.size(), 0));
    for (std::size_t i = 0; i < sub.size(); ++i)
        for (std::size_t k = 0; k < kN; ++k) cols[k][i] = sub[i][k];
    const Mat v = kernel(cols, q);
    if (v.size() != 1 || v[0][0] == 0) return std::nullopt;
    const Integer c = invMod(v[0][0], q);
    Vec l;
    for (const auto& x : v[0]) l.push_back(md(x * c, q));
    return l;
}

bool isHom(const Table& T, const Vec& l, const Integer& q) {
    if (l[0] != 1) return false;
    for (std::size_t i = 0; i < kN; ++i)
        for (std::size_t j = 0; j < kN; ++j) {
            Integer s = 0;
            for (std::size_t k = 0; k < kN; ++k) s += T.t[i][j][k] * l[k];
            if (md(l[i] * l[j] - s, q) != 0) return false;
        }
    return true;
}

unsigned ramIndex(const Table& T, const Vec& g, const Integer& q) {  // dim of O/(P^k + qO) for large k
    const Mat P = idealMod(T, g, q);
    Mat cur = P;
    for (std::size_t it = 0; it < kN; ++it) {
        Mat prods;
        for (const auto& a : cur)
            for (const auto& b : P) prods.push_back(mulMod(T, a, b, q));
        Mat nxt = cur.empty() ? Mat{} : rref(prods, q);
        if (nxt.size() == cur.size()) break;
        cur = nxt;
    }
    return static_cast<unsigned>(kN - cur.size());
}

std::size_t bitLength(const Integer& v) { return v == 0 ? 0 : mpz_sizeinbase(v.get_mpz_t(), 2); }
std::size_t longest(const Vec& v) {
    std::size_t m = 0;
    for (const auto& x : v) m = std::max(m, bitLength(absValue(x)));
    return m;
}

Vec inverseUnit(const Table& T, const Vec& u) {  // solve x u = 1 by Cramer (N(u) = +-1)
    const Mat M = matrixOf(T, u);
    const Integer d = det(M);
    Vec x(kN, 0);
    for (std::size_t i = 0; i < kN; ++i) {
        Mat Mi = M;
        Mi[i] = unitVec(kN, 0);
        x[i] = det(Mi) * d;
    }
    return x;
}

Vec adjugateElement(const Table& T, const Vec& h) {  // h' with h' h = N(h), by Cramer
    const Mat M = matrixOf(T, h);
    Vec x(kN, 0);
    for (std::size_t i = 0; i < kN; ++i) {
        Mat Mi = M;
        Mi[i] = unitVec(kN, 0);
        x[i] = det(Mi);
    }
    return x;
}

std::optional<Vec> quotientOf(const Table& T, const Integer& q, const Vec& h) {  // q / h, if it lies in O
    const Integer N = normOf(T, h);
    if (N == 0) return std::nullopt;
    Vec out;
    for (const auto& v : adjugateElement(T, h)) {
        Integer t = q * v;
        if (!mpz_divisible_p(t.get_mpz_t(), N.get_mpz_t())) return std::nullopt;
        mpz_divexact(t.get_mpz_t(), t.get_mpz_t(), N.get_mpz_t());
        out.push_back(t);
    }
    return out;
}

CubicRowType rowTypeOf(const Table& T, const Integer& q) {
    const std::vector<unsigned> d = residueDegrees(T, q);
    if (d == std::vector<unsigned>{1, 1, 1}) return CubicRowType::Split;
    if (d == std::vector<unsigned>{1, 2}) return CubicRowType::Partial;
    if (d == std::vector<unsigned>{3}) return CubicRowType::Inert;
    if (d == std::vector<unsigned>{1, 1}) return CubicRowType::Ramified2;  // e = 2 and 1
    if (d == std::vector<unsigned>{1}) return CubicRowType::Ramified3;     // e = 3
    throw std::logic_error("impossible splitting");
}

// One prime of norm q from its generator: label and e.
bool primeOfNorm(const Table& T, const Integer& q, const Vec& g, CubicRowPrime& p, std::string& error) {
    if (absValue(normOf(T, g)) != q) { error = "generator norm is not +-" + q.get_str(); return false; }
    const auto l = labelOf(T, g, q);
    if (!l || !isHom(T, *l, q)) { error = "generator gives no ring map to F_q"; return false; }
    p = {{(*l)[0], (*l)[1], (*l)[2]}, ramIndex(T, g, q)};
    return true;
}

bool expandRow(const Table& T, const Integer& q, CubicRowType t, const std::vector<CubicElement>& rec,
               std::vector<CubicRowPrime>& out, std::string& error) {
    out.clear();
    if (rec.size() != cubicRecordedGenerators(t)) { error = "wrong number of generators for the row at " + q.get_str(); return false; }
    const std::string at = " at " + q.get_str();
    CubicRowPrime a, b, c;
    switch (t) {
    case CubicRowType::Inert:
        return true;
    case CubicRowType::Partial:
    case CubicRowType::Ramified3:
        if (!primeOfNorm(T, q, toVec(rec[0]), a, error)) return false;
        if (a.e != (t == CubicRowType::Partial ? 1u : 3u)) { error = "wrong ramification" + at; return false; }
        out = {a};
        return true;
    case CubicRowType::Split: {
        const Vec g1 = toVec(rec[0]), g2 = toVec(rec[1]);
        if (!primeOfNorm(T, q, g1, a, error) || !primeOfNorm(T, q, g2, b, error)) return false;
        if (a.e != 1 || b.e != 1) { error = "wrong ramification" + at; return false; }
        if (!(a.label < b.label)) { error = "recorded generators not in label order" + at; return false; }
        const auto g3 = quotientOf(T, q, mul(T, g1, g2));
        if (!g3 || !primeOfNorm(T, q, *g3, c, error)) { error = "the third prime cannot be derived" + at; return false; }
        if (c.e != 1 || !(b.label < c.label)) { error = "the omitted prime must have the largest label" + at; return false; }
        out = {a, b, c};
        return true;
    }
    case CubicRowType::Ramified2: {
        const Vec g1 = toVec(rec[0]);
        if (!primeOfNorm(T, q, g1, a, error)) return false;
        if (a.e != 2) { error = "the recorded prime must be the one with e = 2" + at; return false; }
        const auto g2 = quotientOf(T, q, mul(T, g1, g1));
        if (!g2 || !primeOfNorm(T, q, *g2, b, error)) { error = "the second prime cannot be derived" + at; return false; }
        if (b.e != 1 || b.label == a.label) { error = "the derived prime is wrong" + at; return false; }
        out = {a, b};  // asset order: larger e first, then label
        return true;
    }
    }
    error = "invalid row type";
    return false;
}

}  // namespace

Integer cubicDiscriminant(const CubicForm& f) {
    const Integer &a = f.a, &b = f.b, &c = f.c, &d = f.d;
    return b * b * c * c - 4 * a * c * c * c - 4 * b * b * b * d - 27 * a * a * d * d + 18 * a * b * c * d;
}

bool isReducedCubicForm(const CubicForm& f) {  // Belabas (forms.py: reduced)
    const Integer &a = f.a, &b = f.b, &c = f.c, &d = f.d;
    const Integer D = cubicDiscriminant(f);
    if (a <= 0 || b < 0 || (b == 0 && d <= 0)) return false;
    if (D < 0) {
        const Integer x = a * d - b * c;
        return d * d - a * a > b * d - a * c && -((a - b) * (a - b)) - a * c < x && x < (a + b) * (a + b) + a * c;
    }
    const Integer P = b * b - 3 * a * c, Q = b * c - 9 * a * d, R = c * c - 3 * b * d;
    if (!(absValue(Q) <= P && P <= R)) return false;
    if (Q == 0 && d >= 0) return false;
    if (P == Q && !(b < absValue(3 * a - b))) return false;
    if (P == R && !(a <= absValue(d) && (absValue(d) != a || b < absValue(c)))) return false;
    return true;
}

unsigned long cubicInertWitness(const CubicForm& f) {
    // A rational root s/y in lowest terms has y | a; for a prime w not dividing a it gives a root
    // mod w. So no root mod such a w proves there is no rational root.
    std::vector<bool> composite(kWitnessLimit + 1, false);
    for (unsigned long w = 2; w <= kWitnessLimit; ++w) {
        if (composite[w]) continue;
        for (unsigned long k = w * w; k <= kWitnessLimit; k += w) composite[k] = true;
        const Integer W(static_cast<unsigned long>(w));
        if (md(f.a, W) == 0) continue;
        const Integer a = md(f.a, W), b = md(f.b, W), c = md(f.c, W), d = md(f.d, W);
        bool root = false;
        for (unsigned long x = 0; x < w && !root; ++x) {
            const Integer X(x);
            root = md(((a * X + b) * X + c) * X + d, W) == 0;
        }
        if (!root) return w;
    }
    return 0;
}

CubicElement cubicMul(const CubicForm& f, const CubicElement& x, const CubicElement& y) {
    const Vec r = mul(tableOf(f), toVec(x), toVec(y));
    return {r[0], r[1], r[2]};
}

Integer cubicNorm(const CubicForm& f, const CubicElement& x) { return normOf(tableOf(f), toVec(x)); }

bool cubicMaximalAt(const CubicForm& f, const Integer& p) { return maximalAt(tableOf(f), p); }

std::vector<unsigned> cubicResidueDegrees(const CubicForm& f, const Integer& p) {
    return residueDegrees(tableOf(f), p);
}

unsigned cubicPrimeDegree(const CubicForm& f, const CubicElement& x, const Integer& p) {
    return primeDegree(tableOf(f), toVec(x), p);
}

bool cubicMinkowskiBelow(const Integer& d, const Integer& x) {
    // n = 3: M_K = (3!/3^3) (4/pi)^r2 sqrt|D|.
    // D > 0 (r2 = 0): M = (2/9) sqrt D < x  <=>  4 D < 81 x^2 (equality is possible: D a square).
    if (d > 0) return 4 * d < 81 * x * x;
    // D < 0 (r2 = 1): M = 8 sqrt|D| / (9 pi) < x  <=>  64 |D| < 81 pi^2 x^2 (never equal).
    const Integer lhs = 64 * absValue(d) * kScale;
    if (lhs < 81 * kPi2Low * x * x) return true;
    if (lhs > 81 * kPi2High * x * x) return false;
    throw std::runtime_error("pi^2 enclosure too coarse for this comparison");
}

Hash256 cubicRingId(const CubicForm& f) {
    Writer w;
    w.text("primechain-next/ring-id");
    w.varint(kCubicCertificateType);
    w.varint(3);  // degree
    signedInteger(w, f.a);
    signedInteger(w, f.b);
    signedInteger(w, f.c);
    signedInteger(w, f.d);
    return sha3(w.data());
}

bool verifyCubicCertificate(const CubicCertificate& cert, const Integer& frontier, const std::vector<Integer>& primes,
                            const PrimeOracle& is_prime, const CertificateLimits& limits, std::string& error) {
    if (cert.version != kVersion1) { error = "unsupported certificate version"; return false; }
    if (encode(cert).size() > limits.certificate_bytes) { error = "certificate exceeds the size limit"; return false; }
    auto too_long = [&](const Integer& v) { return magnitudeBytes(v) > limits.integer_bytes; };
    const CubicForm& f = cert.form;
    if (too_long(f.a) || too_long(f.b) || too_long(f.c) || too_long(f.d)) { error = "integer exceeds the size limit"; return false; }
    for (const auto& fe : cert.factors)
        if (too_long(fe.first)) { error = "integer exceeds the size limit"; return false; }
    for (const auto& g : cert.generators)
        if (too_long(g.p) || too_long(g.g[0]) || too_long(g.g[1]) || too_long(g.g[2])) {
            error = "integer exceeds the size limit";
            return false;
        }
    for (const auto& u : cert.units)
        if (too_long(u[0]) || too_long(u[1]) || too_long(u[2])) { error = "integer exceeds the size limit"; return false; }

    // 1. The name.
    if (!isReducedCubicForm(f)) { error = "the form is not reduced"; return false; }
    const Integer D = cubicDiscriminant(f);
    if (D == 0) { error = "the form has discriminant 0"; return false; }
    if (!eligible(D, frontier, limits.eligibility_exponent)) { error = "ring not eligible at this frontier"; return false; }

    // The factorization of |D|: increasing primes, positive exponents, product |D|.
    Integer prod = 1;
    for (std::size_t i = 0; i < cert.factors.size(); ++i) {
        const auto& [p, e] = cert.factors[i];
        if (e == 0 || p < 2 || (i > 0 && p <= cert.factors[i - 1].first)) { error = "factors of |D| not increasing"; return false; }
        if (e > 64) { error = "factor exponent too large"; return false; }
        if (!is_prime(p)) { error = "factor " + p.get_str() + " of |D| is not prime"; return false; }
        Integer pe;
        mpz_pow_ui(pe.get_mpz_t(), p.get_mpz_t(), static_cast<unsigned long>(e));
        prod *= pe;
        if (prod > absValue(D)) { error = "factors exceed |D|"; return false; }
    }
    if (prod != absValue(D)) { error = "factors do not multiply to |D|"; return false; }

    // 2. A field.
    if (cubicInertWitness(f) == 0) { error = "cannot show that the form has no rational root"; return false; }

    // 3. The full ring of integers.
    const Table T = tableOf(f);
    for (const auto& [p, e] : cert.factors)
        if (e >= 2 && !maximalAt(T, p)) { error = "the ring is not maximal at " + p.get_str(); return false; }

    // 4. A PID: every prime ideal of norm <= M_K, other than an inert pO, has a generator.
    std::size_t next = 0;
    bool covered = false;
    for (const auto& p : primes) {
        if (cubicMinkowskiBelow(D, p)) { covered = true; break; }  // p > M_K
        if (next < cert.generators.size() && cert.generators[next].p < p) {
            error = "generator for " + cert.generators[next].p.get_str() + ", which is not a chain prime here";
            return false;
        }
        std::vector<unsigned> want;
        for (unsigned fdeg : residueDegrees(T, p)) {
            if (fdeg >= kN) continue;  // inert: generated by p
            Integer pf;
            mpz_pow_ui(pf.get_mpz_t(), p.get_mpz_t(), fdeg);
            if (!cubicMinkowskiBelow(D, pf)) want.push_back(fdeg);
        }
        std::vector<unsigned> have;
        std::set<Mat> seen;
        for (; next < cert.generators.size() && cert.generators[next].p == p; ++next) {
            const Vec g = toVec(cert.generators[next].g);
            const unsigned fdeg = primeDegree(T, g, p);
            if (fdeg == 0) { error = "generator at " + p.get_str() + " does not generate a prime ideal"; return false; }
            if (!seen.insert(idealMod(T, g, p)).second) { error = "two generators of one prime ideal at " + p.get_str(); return false; }
            have.push_back(fdeg);
        }
        std::sort(have.begin(), have.end());
        if (have != want) { error = "primes missing or extra at " + p.get_str(); return false; }
    }
    if (!covered) { error = "prime list does not reach the Minkowski bound"; return false; }
    if (next != cert.generators.size()) { error = "certificate lists generators that are not required"; return false; }

    // Units: as many as the unit rank, each of norm +-1 and not +-1 itself. (Full rank is not yet
    // shown, degree-sheets.md row 8: they feed only the length cap, which is measured, not enforced.)
    const std::size_t rank = D > 0 ? 2 : 1;
    if (cert.units.size() != rank) { error = "wrong number of units for this signature"; return false; }
    for (const auto& u : cert.units) {
        const Integer n = cubicNorm(f, u);
        if (n != 1 && n != -1) { error = "a unit must have norm +-1"; return false; }
        if (u[1] == 0 && u[2] == 0) { error = "a unit must differ from +-1"; return false; }
    }
    return true;
}

bool checkCubicRow(const CubicForm& f, const Integer& q, const std::vector<CubicElement>& generators,
                   std::vector<CubicRowPrime>& out, std::string& error) {
    out.clear();
    const Table T = tableOf(f);
    const std::vector<unsigned> degs = residueDegrees(T, q);
    const auto want = static_cast<std::size_t>(std::count(degs.begin(), degs.end(), 1u));
    if (generators.size() != want) { error = "wrong number of primes of norm " + q.get_str(); return false; }
    for (const auto& ge : generators) {
        const Vec g = toVec(ge);
        if (absValue(normOf(T, g)) != q) { error = "generator norm is not +-" + q.get_str(); return false; }
        const auto l = labelOf(T, g, q);
        if (!l || !isHom(T, *l, q)) { error = "generator gives no ring map to F_q"; return false; }
        out.push_back({{(*l)[0], (*l)[1], (*l)[2]}, ramIndex(T, g, q)});
    }
    std::sort(out.begin(), out.end(), [](const CubicRowPrime& x, const CubicRowPrime& y) { return x.label < y.label; });
    for (std::size_t i = 1; i < out.size(); ++i)
        if (out[i].label == out[i - 1].label) { error = "two generators of one prime of norm " + q.get_str(); return false; }
    return true;
}

bool cubicWithinLengthCap(const CubicForm& f, const std::vector<CubicElement>& units, const Integer& q,
                          const CubicElement& g, unsigned margin_bits) {
    const Table T = tableOf(f);
    std::size_t U = 0;
    for (const auto& u : units) {
        const Vec uv = toVec(u);
        U += std::max(longest(uv), longest(inverseUnit(T, uv)));
    }
    // longest(g) <= bits(q)/3 + U + margin, in integers.
    return kN * longest(toVec(g)) <= bitLength(q) + kN * (U + margin_bits);
}


// ---------------------------------------------------------------- stage 3: rows, segments, encodings

CubicRowType cubicRowType(const CubicForm& f, const Integer& q) { return rowTypeOf(tableOf(f), q); }

std::size_t cubicRecordedGenerators(CubicRowType t) {
    switch (t) {
    case CubicRowType::Inert: return 0;
    case CubicRowType::Split: return 2;
    default: return 1;
    }
}

bool expandCubicRow(const CubicForm& f, const Integer& q, CubicRowType t, const std::vector<CubicElement>& recorded,
                    std::vector<CubicRowPrime>& out, std::string& error) {
    const Table T = tableOf(f);
    if (rowTypeOf(T, q) != t) { error = "wrong row type at " + q.get_str(); return false; }
    return expandRow(T, q, t, recorded, out, error);
}

Bytes encode(const CubicCertificate& cert) {
    Writer w;
    w.varint(cert.version);
    w.varint(kCubicCertificateType);
    signedInteger(w, cert.form.a);
    signedInteger(w, cert.form.b);
    signedInteger(w, cert.form.c);
    signedInteger(w, cert.form.d);
    w.varint(cert.factors.size());
    for (const auto& [p, e] : cert.factors) { w.integer(p); w.varint(e); }
    w.varint(cert.generators.size());
    for (const auto& g : cert.generators) { w.integer(g.p); element(w, g.g); }
    w.varint(cert.units.size());
    for (const auto& u : cert.units) element(w, u);
    return w.data();
}

bool decode(const Bytes& data, CubicCertificate& out, const CertificateLimits& limits, std::string& error) {
    out = {};
    if (data.size() > limits.certificate_bytes) { error = "certificate exceeds the size limit"; return false; }
    Reader r(data, static_cast<std::size_t>(limits.integer_bytes));
    std::uint64_t type = 0, count = 0;
    auto fail = [&](const std::string& why) { error = r.error().empty() ? why : why + ": " + r.error(); return false; };
    if (!r.varint(out.version) || out.version != kVersion1) return fail("unsupported certificate version");
    if (!r.varint(type) || type != kCubicCertificateType) return fail("not a cubic certificate");
    if (!signedInteger(r, out.form.a) || !signedInteger(r, out.form.b) || !signedInteger(r, out.form.c) ||
        !signedInteger(r, out.form.d))
        return fail("bad form");
    if (!r.varint(count) || count > data.size()) return fail("bad factor count");
    for (std::uint64_t i = 0; i < count; ++i) {
        Integer p;
        std::uint64_t e = 0;
        if (!r.integer(p) || !r.varint(e)) return fail("bad factor");
        out.factors.emplace_back(p, e);
    }
    if (!r.varint(count) || count > data.size()) return fail("bad generator count");
    for (std::uint64_t i = 0; i < count; ++i) {
        CubicGenerator g;
        if (!r.integer(g.p) || !element(r, g.g)) return fail("bad generator");
        out.generators.push_back(g);
    }
    if (!r.varint(count) || count > 2) return fail("bad unit count");
    for (std::uint64_t i = 0; i < count; ++i) {
        CubicElement u;
        if (!element(r, u)) return fail("bad unit");
        out.units.push_back(u);
    }
    if (!r.done()) return fail("trailing bytes after certificate");
    return true;
}

void encodeCubicSegmentBody(Writer& w, const CubicSegment& s) {
    w.varint(s.rows.size());
    for (std::size_t i = 0; i < s.rows.size(); i += 2) {
        std::uint8_t byte = static_cast<std::uint8_t>(s.rows[i]);
        if (i + 1 < s.rows.size()) byte |= static_cast<std::uint8_t>(static_cast<std::uint8_t>(s.rows[i + 1]) << 4);
        w.u8(byte);
    }
    w.varint(s.generators.size());
    for (const auto& g : s.generators) element(w, g);
}

bool decodeCubicSegmentBody(Reader& r, CubicSegment& out, const SegmentLimits& limits, std::string& error) {
    auto fail = [&](const std::string& why) { error = r.error().empty() ? why : why + ": " + r.error(); return false; };
    std::uint64_t count = 0;
    out.rows.clear();
    out.generators.clear();
    if (!r.varint(count) || count == 0 || count > limits.inert_rows + limits.paid_rows) return fail("bad row count");
    for (std::uint64_t i = 0; i < count; i += 2) {
        std::uint8_t byte = 0;
        if (!r.u8(byte)) return fail("truncated row types");
        for (std::uint64_t k = 0; k < 2; ++k) {
            const std::uint8_t code = (byte >> (4 * k)) & 15;
            if (i + k >= count) {
                if (code != 0) return fail("non-zero padding bits in row types");
                continue;
            }
            if (code > 4) return fail("invalid row type");
            out.rows.push_back(static_cast<CubicRowType>(code));
        }
    }
    // At most two recorded generators per paid row.
    if (!r.varint(count) || count > 2 * limits.paid_rows) return fail("bad generator count");
    for (std::uint64_t i = 0; i < count; ++i) {
        CubicElement g;
        if (!element(r, g)) return fail("bad generator");
        out.generators.push_back(g);
    }
    return true;
}

Bytes encode(const CubicSegment& s) {
    Writer w;
    w.varint(s.version);
    w.hash(s.ring_id);
    w.integer(s.start);
    encodeCubicSegmentBody(w, s);
    return w.data();
}

bool decode(const Bytes& data, CubicSegment& out, const SegmentLimits& limits, std::size_t max_integer_bytes,
            std::string& error) {
    out = {};
    Reader r(data, max_integer_bytes);
    auto fail = [&](const std::string& why) { error = r.error().empty() ? why : why + ": " + r.error(); return false; };
    if (!r.varint(out.version) || out.version != kVersion1) return fail("unsupported segment version");
    if (!r.hash(out.ring_id) || !r.integer(out.start)) return fail("bad segment header");
    if (!decodeCubicSegmentBody(r, out, limits, error)) return false;
    if (!r.done()) return fail("trailing bytes after segment");
    return true;
}

bool checkCubicSegment(const CubicForm& f, std::uint64_t ring_number, const CubicSegment& s,
                       const std::vector<Integer>& primes, const SegmentLimits& limits,
                       std::vector<CubicRingPrime>& out, std::string& error) {
    out.clear();
    if (s.version != kVersion1) { error = "unsupported segment version"; return false; }
    if (s.ring_id != cubicRingId(f)) { error = "segment is for another ring"; return false; }
    if (primes.empty() || primes.front() != s.start) { error = "segment does not start at the ring's next prime"; return false; }
    if (limits.paid_rows == 0 || limits.inert_rows == 0) { error = "segment limits must be positive"; return false; }
    const Table T = tableOf(f);
    std::uint64_t paid = 0;
    std::size_t used = 0, end = 0;
    for (std::size_t k = 0;; ++k) {
        if (k >= primes.size()) { error = "segment would run past the frontier"; return false; }
        if (k >= s.rows.size()) { error = "segment ends before its end (R7)"; return false; }
        const Integer& q = primes[k];
        const CubicRowType t = rowTypeOf(T, q);
        if (s.rows[k] != t) { error = "wrong row type at " + q.get_str(); return false; }
        if (t != CubicRowType::Inert) {
            const std::size_t need = cubicRecordedGenerators(t);
            if (used + need > s.generators.size()) { error = "missing generator at " + q.get_str(); return false; }
            std::vector<CubicElement> rec(s.generators.begin() + static_cast<std::ptrdiff_t>(used),
                                          s.generators.begin() + static_cast<std::ptrdiff_t>(used + need));
            used += need;
            for (const auto& g : rec)  // [65] generator size, a policy tool
                for (const auto& c : g)
                    if (magnitudeBytes(c) > limits.generator_bytes) {
                        error = "generator exceeds the size limit (parameter 65) at " + q.get_str();
                        return false;
                    }
            std::vector<CubicRowPrime> ps;
            if (!expandRow(T, q, t, rec, ps, error)) return false;
            for (std::size_t i = 0; i < ps.size(); ++i)
                out.push_back({ring_number, q, static_cast<std::uint32_t>(i), ps[i].e, {ps[i].label[1], ps[i].label[2]}});
            if (++paid == limits.paid_rows) { end = k; break; }
        } else if (paid > 0 || k + 1 == limits.inert_rows) {
            end = k;
            break;
        }
    }
    if (s.rows.size() != end + 1) { error = "segment continues past its end (R7)"; return false; }
    if (used != s.generators.size()) { error = "segment carries extra generators"; return false; }
    return true;
}


// ---------------------------------------------------------------- mining (not consensus code)
namespace {

using Poly = std::vector<Integer>;  // mod q, low degree first, no leading zeros

void trim(Poly& a) { while (!a.empty() && a.back() == 0) a.pop_back(); }
Poly polyMod(Poly a, const Poly& m, const Integer& q) {  // m monic
    for (auto& c : a) c = md(c, q);
    trim(a);
    while (a.size() >= m.size()) {
        const Integer c = a.back();
        const std::size_t sh = a.size() - m.size();
        for (std::size_t i = 0; i < m.size(); ++i) a[sh + i] = md(a[sh + i] - c * m[i], q);
        trim(a);
    }
    return a;
}
Poly polyMulMod(const Poly& a, const Poly& b, const Poly& m, const Integer& q) {
    if (a.empty() || b.empty()) return {};
    Poly r(a.size() + b.size() - 1, 0);
    for (std::size_t i = 0; i < a.size(); ++i)
        for (std::size_t j = 0; j < b.size(); ++j) r[i + j] += a[i] * b[j];
    return polyMod(r, m, q);
}
Poly polyPowMod(Poly b, Integer e, const Poly& m, const Integer& q) {
    Poly r = polyMod({1}, m, q);
    b = polyMod(b, m, q);
    while (e > 0) {
        if (mpz_odd_p(e.get_mpz_t())) r = polyMulMod(r, b, m, q);
        b = polyMulMod(b, b, m, q);
        e /= 2;
    }
    return r;
}
Poly monic(Poly a, const Integer& q) {
    trim(a);
    if (a.empty()) return a;
    const Integer c = invMod(a.back(), q);
    for (auto& x : a) x = md(x * c, q);
    return a;
}
Poly polyGcd(Poly a, Poly b, const Integer& q) {
    a = monic(a, q);
    b = monic(b, q);
    while (!b.empty()) {
        Poly r = polyMod(a, b, q);
        a = b;
        b = monic(r, q);
    }
    return a;
}
void splitRoots(const Poly& g, const Integer& q, std::vector<Integer>& out) {  // g monic, squarefree, split
    if (g.size() <= 1) return;
    if (g.size() == 2) { out.push_back(md(-g[0], q)); return; }
    for (unsigned long d = 1;; ++d) {
        Poly s = polyPowMod({Integer(d), 1}, (q - 1) / 2, g, q);
        if (s.empty()) continue;
        s[0] = md(s[0] - 1, q);
        trim(s);
        const Poly h = polyGcd(g, s, q);
        if (h.size() > 1 && h.size() < g.size()) {
            splitRoots(h, q, out);
            // g / h
            Poly quo(g.size() - h.size() + 1, 0), rem = g;
            for (std::size_t i = quo.size(); i-- > 0;) {
                quo[i] = rem[i + h.size() - 1];
                for (std::size_t j = 0; j < h.size(); ++j) rem[i + j] = md(rem[i + j] - quo[i] * h[j], q);
            }
            splitRoots(monic(quo, q), q, out);
            return;
        }
    }
}
std::vector<Integer> rootsMod(Poly f, const Integer& q) {  // the distinct roots in F_q
    f = monic(f, q);
    std::vector<Integer> out;
    if (f.size() <= 1) return out;
    if (q < 64) {
        for (unsigned long x = 0; x < q.get_ui(); ++x) {
            Integer v = 0;
            for (std::size_t i = f.size(); i-- > 0;) v = md(v * x + f[i], q);
            if (v == 0) out.push_back(Integer(x));
        }
        return out;
    }
    Poly h = polyPowMod({0, 1}, q, f, q);  // x^q mod f
    h.resize(std::max<std::size_t>(h.size(), 2), 0);
    h[1] = md(h[1] - 1, q);
    trim(h);
    splitRoots(h.empty() ? f : polyGcd(f, h, q), q, out);
    std::sort(out.begin(), out.end());
    return out;
}

// The ring maps O -> F_q, as labels (1, image of w, image of t).
std::vector<Vec> homsMod(const Table& T, const Integer& q) {
    const Mat M = matrixOf(T, unitVec(kN, 1));  // multiplication by w
    const Integer tr = M[0][0] + M[1][1] + M[2][2];
    const Integer m2 = M[0][0] * M[1][1] - M[0][1] * M[1][0] + M[0][0] * M[2][2] - M[0][2] * M[2][0] +
                       M[1][1] * M[2][2] - M[1][2] * M[2][1];
    const Integer dt = det(M);
    std::vector<Vec> out;
    auto consider = [&](const Vec& l) {
        if (isHom(T, l, q) && std::find(out.begin(), out.end(), l) == out.end()) out.push_back(l);
    };
    const Integer ad = -T.t[1][2][0];  // w t = -ad
    for (const Integer& l1 : rootsMod({-dt, m2, -tr, 1}, q)) {
        if (l1 != 0) {
            consider({1, l1, md(-ad * invMod(l1, q), q)});
        } else {  // t^2 = t2[0] + t2[1] w + t2[2] t, with w -> 0
            const Vec& t2 = T.t[2][2];
            for (const Integer& l2 : rootsMod({-t2[0], -t2[2], 1}, q)) consider({1, 0, l2});
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

using C = std::complex<long double>;
struct Embeddings {
    std::array<C, 3> w, t;  // sigma_k(w), sigma_k(t)
};
Embeddings embeddingsOf(const Table& T) {
    const Mat M = matrixOf(T, unitVec(kN, 1));
    const Integer tr_i = M[0][0] + M[1][1] + M[2][2];
    const Integer m2_i = M[0][0] * M[1][1] - M[0][1] * M[1][0] + M[0][0] * M[2][2] - M[0][2] * M[2][0] + M[1][1] * M[2][2] -
                         M[1][2] * M[2][1];
    const Integer dt_i = det(M);
    const long double tr = mpz_get_d(tr_i.get_mpz_t()), m2 = mpz_get_d(m2_i.get_mpz_t()), dt = mpz_get_d(dt_i.get_mpz_t());
    auto f = [&](C x) { return ((x - tr) * x + m2) * x - dt; };
    auto df = [&](C x) { return (C(3) * x - C(2) * tr) * x + m2; };
    std::array<C, 3> z{C(0.4L, 0.9L), C(0.4L, 0.9L) * C(0.4L, 0.9L), C(0.4L, 0.9L) * C(0.4L, 0.9L) * C(0.4L, 0.9L)};
    const long double scale = 1 + std::abs(tr) + std::sqrt(std::abs(m2)) + std::cbrt(std::abs(dt));
    for (auto& x : z) x *= scale;
    for (int it = 0; it < 500; ++it)  // Durand-Kerner
        for (std::size_t i = 0; i < 3; ++i) {
            C den = 1;
            for (std::size_t j = 0; j < 3; ++j)
                if (j != i) den *= z[i] - z[j];
            if (std::abs(den) > 0) z[i] -= f(z[i]) / den;
        }
    for (auto& x : z)
        for (int it = 0; it < 8; ++it)
            if (std::abs(df(x)) > 0) x -= f(x) / df(x);
    Embeddings e;
    const long double ad = -mpz_get_d(T.t[1][2][0].get_mpz_t());
    for (std::size_t k = 0; k < 3; ++k) {
        e.w[k] = z[k];
        e.t[k] = -ad / z[k];
    }
    return e;
}
long double t2Dot(const Embeddings& e, const Vec& u, const Vec& v) {
    long double s = 0;
    for (std::size_t k = 0; k < 3; ++k) {
        const C a = (long double)mpz_get_d(u[0].get_mpz_t()) + (long double)mpz_get_d(u[1].get_mpz_t()) * e.w[k] +
                    (long double)mpz_get_d(u[2].get_mpz_t()) * e.t[k];
        const C b = (long double)mpz_get_d(v[0].get_mpz_t()) + (long double)mpz_get_d(v[1].get_mpz_t()) * e.w[k] +
                    (long double)mpz_get_d(v[2].get_mpz_t()) * e.t[k];
        s += (a * std::conj(b)).real();
    }
    return s;
}
void lll(const Embeddings& e, std::array<Vec, 3>& b) {
    for (int guard = 0; guard < 10000; ++guard) {
        // Gram-Schmidt
        long double mu[3][3] = {}, B[3] = {};
        std::array<std::array<long double, 3>, 3> G{};
        for (std::size_t i = 0; i < 3; ++i)
            for (std::size_t j = 0; j < 3; ++j) G[i][j] = t2Dot(e, b[i], b[j]);
        for (std::size_t i = 0; i < 3; ++i) {
            B[i] = G[i][i];
            for (std::size_t j = 0; j < i; ++j) {
                long double s = G[i][j];
                for (std::size_t k = 0; k < j; ++k) s -= mu[j][k] * mu[i][k] * B[k];
                mu[i][j] = s / B[j];
                B[i] -= mu[i][j] * mu[i][j] * B[j];
            }
        }
        bool changed = false;
        for (std::size_t i = 1; i < 3 && !changed; ++i) {
            for (std::size_t j = i; j-- > 0;) {
                const long double r = std::round(mu[i][j]);
                if (r != 0) {
                    const Integer ri(static_cast<double>(r));
                    for (std::size_t k = 0; k < 3; ++k) b[i][k] -= ri * b[j][k];
                    changed = true;
                    break;
                }
            }
            if (changed) break;
            if (B[i] < (0.99L - mu[i][i - 1] * mu[i][i - 1]) * B[i - 1]) {
                std::swap(b[i], b[i - 1]);
                changed = true;
            }
        }
        if (!changed) return;
    }
}

Vec divideBy(const Table& T, const Vec& x, const Vec& g, bool& ok) {  // x / g, if it lies in O
    const Integer N = normOf(T, g);
    Vec out;
    ok = N != 0;
    if (!ok) return out;
    for (auto v : mul(T, x, adjugateElement(T, g))) {
        if (!mpz_divisible_p(v.get_mpz_t(), N.get_mpz_t())) { ok = false; return {}; }
        mpz_divexact(v.get_mpz_t(), v.get_mpz_t(), N.get_mpz_t());
        out.push_back(v);
    }
    return out;
}

// A generator of the prime with label l above q, or nothing.
std::optional<Vec> generatorOf(const Table& T, const Embeddings& e, const CubicCertificate& cert, const Integer& q,
                               const Vec& l) {
    for (const auto& g : cert.generators)  // q below the Minkowski bound: the certificate has it
        if (g.p == q) {
            const Vec v = toVec(g.g);
            if (absValue(normOf(T, v)) == q && labelOf(T, v, q) == l) return v;
        }
    std::array<Vec, 3> b{Vec{q, 0, 0}, Vec{md(-l[1], q), 1, 0}, Vec{md(-l[2], q), 0, 1}};
    lll(e, b);
    std::vector<std::pair<long double, Vec>> cands;
    const int K = 3;
    for (int i = -K; i <= K; ++i)
        for (int j = -K; j <= K; ++j)
            for (int k = 0; k <= K; ++k) {  // x and -x generate the same ideal
                if (k == 0 && (j < 0 || (j == 0 && i <= 0))) continue;
                Vec x(kN, 0);
                for (std::size_t c = 0; c < kN; ++c) x[c] = i * b[0][c] + j * b[1][c] + k * b[2][c];
                cands.emplace_back(t2Dot(e, x, x), x);
            }
    std::sort(cands.begin(), cands.end(), [](const auto& u, const auto& v) { return u.first < v.first; });
    for (auto& [len, x] : cands) {
        Integer N = absValue(normOf(T, x));
        if (N == 0 || !mpz_divisible_p(N.get_mpz_t(), q.get_mpz_t())) continue;
        // Clear the small primes of N / q with the certificate's generators (and rational primes for inert ones).
        for (bool progress = true; N != q && progress;) {
            progress = false;
            Integer m = N / q;
            for (const auto& g : cert.generators) {
                if (!mpz_divisible_p(m.get_mpz_t(), g.p.get_mpz_t())) continue;
                bool ok = false;
                Vec y = divideBy(T, x, toVec(g.g), ok);
                if (ok && labelOf(T, y, q) == l) { x = y; N = absValue(normOf(T, x)); progress = true; break; }
            }
            if (progress) continue;
            for (unsigned long p = 2; p < 1000 && !progress; ++p)  // inert p: pO is prime, x / p
                if (mpz_divisible_ui_p(m.get_mpz_t(), p * p * p) && mpz_probab_prime_p(Integer(p).get_mpz_t(), 25) &&
                    std::all_of(x.begin(), x.end(), [&](const Integer& c) { return mpz_divisible_ui_p(c.get_mpz_t(), p); })) {
                    for (auto& c : x) c /= p;
                    N = absValue(normOf(T, x));
                    progress = true;
                }
        }
        if (N == q && labelOf(T, x, q) == l) return x;
    }
    return std::nullopt;
}

}  // namespace

bool cubicMineRow(const CubicCertificate& cert, const Integer& q, CubicRowType& type, std::vector<CubicElement>& recorded,
                  std::string& error) {
    recorded.clear();
    const Table T = tableOf(cert.form);
    type = rowTypeOf(T, q);
    if (type == CubicRowType::Inert) return true;
    const std::vector<Vec> labels = homsMod(T, q);
    const Embeddings e = embeddingsOf(T);
    std::vector<std::pair<CubicRowPrime, Vec>> ps;
    for (const auto& l : labels) {
        const auto g = generatorOf(T, e, cert, q, l);
        if (!g) { error = "no generator found at " + q.get_str(); return false; }
        CubicRowPrime p;
        if (!primeOfNorm(T, q, *g, p, error)) return false;
        ps.emplace_back(p, *g);
    }
    std::stable_sort(ps.begin(), ps.end(), [](const auto& x, const auto& y) {  // asset order
        return x.first.e != y.first.e ? x.first.e > y.first.e : x.first.label < y.first.label;
    });
    const std::size_t need = cubicRecordedGenerators(type);
    if (ps.size() < need) { error = "too few primes at " + q.get_str(); return false; }
    for (std::size_t i = 0; i < need; ++i) recorded.push_back({ps[i].second[0], ps[i].second[1], ps[i].second[2]});
    std::vector<CubicRowPrime> check;
    return expandRow(T, q, type, recorded, check, error);
}

}  // namespace primechain::next
