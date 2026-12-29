// Tests for the cubic checker (next/src/rings_cubic.cpp) against experiments/degrees/cubic_vectors.txt,
// which experiments/degrees/to_vectors.py writes from PARI's data and degree.py's labels.
//   primechain-next-cubic-tests fields|nonpid|forms|rows|corrupt|wire|mine|bench VECTORS
#include "primechain_next/rings_cubic.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace primechain;
using namespace primechain::next;

namespace {

int failures = 0;
#define CHECK(cond)                                                                             \
    do {                                                                                        \
        if (!(cond)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++failures; } \
    } while (0)

struct RowPrime {
    CubicElement g;
    unsigned e;
    std::array<Integer, 3> label;
};
struct Row {
    Integer q;
    std::vector<RowPrime> primes;
};
struct Field {
    CubicCertificate cert;
    Integer d;
    std::vector<Row> rows;
};
struct Bare {  // nopid, reducible, nonmaximal
    CubicForm form;
    Integer d;
    std::vector<std::pair<Integer, std::uint64_t>> factors;
};

struct Vectors {
    std::vector<Field> fields;
    std::vector<Bare> nopid, reducible, nonmaximal;
};

Vectors load(const std::string& path) {
    Vectors v;
    std::ifstream in(path);
    if (!in) { std::printf("cannot read %s\n", path.c_str()); std::exit(2); }
    std::string line;
    Field* field = nullptr;
    Bare* bare = nullptr;
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::string tag;
        s >> tag;
        auto num = [&]() { std::string t; s >> t; return Integer(t); };
        auto form = [&]() { CubicForm f; f.a = num(); f.b = num(); f.c = num(); f.d = num(); return f; };
        if (tag == "field") {
            v.fields.emplace_back();
            field = &v.fields.back();
            bare = nullptr;
            field->cert.form = form();
            field->d = num();
        } else if (tag == "nopid" || tag == "nonmaximal" || tag == "reducible") {
            auto& list = tag == "nopid" ? v.nopid : tag == "nonmaximal" ? v.nonmaximal : v.reducible;
            list.emplace_back();
            bare = &list.back();
            field = nullptr;
            bare->form = form();
            bare->d = num();
        } else if (tag == "fac") {
            const Integer p = num();
            const auto e = static_cast<std::uint64_t>(num().get_ui());
            (field ? field->cert.factors : bare->factors).push_back({p, e});
        } else if (tag == "gen") {
            CubicGenerator g;
            g.p = num();
            g.g = {num(), num(), num()};
            field->cert.generators.push_back(g);
        } else if (tag == "unit") {
            field->cert.units.push_back({num(), num(), num()});
        } else if (tag == "row") {
            field->rows.push_back({num(), {}});
        } else if (tag == "prime") {
            RowPrime p;
            p.g = {num(), num(), num()};
            p.e = static_cast<unsigned>(num().get_ui());
            p.label = {num(), num(), num()};
            field->rows.back().primes.push_back(p);
        } else if (tag == "end") {
            field = nullptr;
            bare = nullptr;
        }
    }
    return v;
}

const std::vector<Integer>& chainPrimes() {
    static std::vector<Integer> out;
    if (out.empty()) {
        const unsigned long n = 200000;
        std::vector<bool> c(n + 1, false);
        for (unsigned long i = 2; i <= n; ++i) {
            if (c[i]) continue;
            out.emplace_back(i);
            for (unsigned long k = i * i; k <= n; k += i) c[k] = true;
        }
    }
    return out;
}
bool isPrime(const Integer& n) { return mpz_probab_prime_p(n.get_mpz_t(), 30) > 0; }
const Integer kFrontier("1000000000");
CertificateLimits limits() { return CertificateLimits{}; }

bool verify(const CubicCertificate& c, std::string& error) {
    return verifyCubicCertificate(c, kFrontier, chainPrimes(), isPrime, limits(), error);
}

std::vector<CubicRowPrime> expected(const Row& r) {
    std::vector<CubicRowPrime> out;
    for (const auto& p : r.primes) out.push_back({p.label, p.e});
    std::sort(out.begin(), out.end(), [](const CubicRowPrime& x, const CubicRowPrime& y) { return x.label < y.label; });
    return out;
}
std::vector<CubicRowPrime> assetOrder(const Row& r) {  // larger e first, then label
    std::vector<CubicRowPrime> out = expected(r);
    std::stable_sort(out.begin(), out.end(), [](const CubicRowPrime& x, const CubicRowPrime& y) { return x.e > y.e; });
    return out;
}
std::vector<CubicElement> generatorsOf(const Row& r) {
    std::vector<CubicElement> g;
    for (const auto& p : r.primes) g.push_back(p.g);
    return g;
}

// ---- fields: every certificate is accepted
void fields(const Vectors& v) {
    std::set<Hash256> ids;
    std::size_t real = 0;
    for (const auto& f : v.fields) {
        std::string error;
        const bool ok = verify(f.cert, error);
        if (!ok) std::printf("  refused %s: %s\n", f.d.get_str().c_str(), error.c_str());
        CHECK(ok);
        CHECK(cubicDiscriminant(f.cert.form) == f.d);
        CHECK(isReducedCubicForm(f.cert.form));
        CHECK(cubicInertWitness(f.cert.form) != 0);
        CHECK(ids.insert(cubicRingId(f.cert.form)).second);
        real += f.d > 0;
    }
    std::printf("fields: %zu certificates (%zu real, %zu complex), %d failures\n", v.fields.size(), real,
                v.fields.size() - real, failures);
}

// ---- nonpid: a non-PID has no complete certificate
void nonpid(const Vectors& v) {
    for (const auto& b : v.nopid) {
        CubicCertificate c;
        c.form = b.form;
        c.factors = b.factors;
        std::string error;
        CHECK(!verify(c, error));
        CHECK(error.rfind("primes missing", 0) == 0);
        CHECK(cubicInertWitness(b.form) != 0);  // they are fields, only not PIDs
    }
    std::printf("nonpid: %zu refused, %d failures\n", v.nopid.size(), failures);
}

// ---- forms: not fields, not maximal, and the reduced form is the only name
CubicForm act(const CubicForm& f, int g) {  // generators of GL2(Z), twisted by det as Delone-Faddeev
    const Integer &a = f.a, &b = f.b, &c = f.c, &d = f.d;
    switch (g) {
    case 0: return {a, 3 * a + b, 3 * a + 2 * b + c, a + b + c + d};      // f(x + y, y)
    case 1: return {a, -3 * a + b, 3 * a - 2 * b + c, -a + b - c + d};    // f(x - y, y)
    case 2: return {-d, c, -b, a};                                        // f(y, -x)
    default: return {-a, b, -c, d};                                       // -f(x, -y)
    }
}
void formsTest(const Vectors& v) {
    for (const auto& b : v.reducible) {
        CHECK(cubicInertWitness(b.form) == 0);
        CubicCertificate c;
        c.form = b.form;
        std::string error;
        CHECK(!verify(c, error));
    }
    std::size_t nonmax = 0;
    for (const auto& b : v.nonmaximal) {
        CubicCertificate c;
        c.form = b.form;
        c.factors = b.factors;
        std::string error;
        CHECK(!verify(c, error));
        nonmax += error.rfind("the ring is not maximal", 0) == 0;
    }
    CHECK(nonmax == v.nonmaximal.size());
    // Uniqueness: forms in the orbit of a reduced form (words of length <= 4) are not reduced, unless
    // they are the form itself.
    std::size_t tried = 0;
    for (const auto& f : v.fields) {
        std::vector<CubicForm> layer{f.cert.form};
        for (int len = 0; len < 4; ++len) {
            std::vector<CubicForm> nxt;
            for (const auto& g : layer)
                for (int k = 0; k < 4; ++k) {
                    const CubicForm h = act(g, k);
                    CHECK(cubicDiscriminant(h) == f.d);
                    ++tried;
                    if (isReducedCubicForm(h) && !(h == f.cert.form)) {
                        std::printf("  second reduced form for D = %s\n", f.d.get_str().c_str());
                        CHECK(false);
                    }
                    nxt.push_back(h);
                }
            layer = nxt;
        }
    }
    std::printf("forms: %zu reducible refused, %zu non-maximal refused as not maximal, %zu equivalent forms not reduced, %d failures\n",
                v.reducible.size(), nonmax, tried, failures);
}

// ---- rows: every mined row checks and gives degree.py's labels
void rows(const Vectors& v) {
    std::size_t n = 0, generators = 0;
    for (const auto& f : v.fields)
        for (const auto& r : f.rows) {
            std::vector<CubicRowPrime> out;
            std::string error;
            const bool ok = checkCubicRow(f.cert.form, r.q, generatorsOf(r), out, error);
            if (!ok) std::printf("  row %s in %s: %s\n", r.q.get_str().c_str(), f.d.get_str().c_str(), error.c_str());
            CHECK(ok);
            CHECK(out == expected(r));
            ++n;
            generators += r.primes.size();
        }
    std::printf("rows: %zu rows, %zu generators, %d failures\n", n, generators, failures);
}

// ---- corrupt: tampered rows and certificates are refused; associates are accepted
void corrupt(const Vectors& v) {
    std::size_t tried = 0, caught = 0, assoc = 0;
    const char* what = "";
    const Field* cur = nullptr;
    auto refused = [&](bool ok) {
        ++tried;
        caught += !ok;
        if (ok) std::printf("  accepted: %s in D = %s\n", what, cur->d.get_str().c_str());
        if (ok) CHECK(false);
    };
    for (const auto& f : v.fields) {
        cur = &f;
        const CubicForm& form = f.cert.form;
        const CubicElement& u = f.cert.units[0];
        for (const auto& r : f.rows) {
            const auto gens = generatorsOf(r);
            std::vector<CubicRowPrime> out;
            std::string error;
            if (!gens.empty()) {
                for (int k = 0; k < 3; ++k) {  // a changed coefficient, where it changes the norm
                    auto g = gens;
                    g[0][k] += 1;
                    if (abs(cubicNorm(form, g[0])) != abs(cubicNorm(form, gens[0]))) {
                        what = "a changed coefficient";
                        const bool ok = checkCubicRow(form, r.q, g, out, error);
                        refused(ok);
                    }
                }
                what = "a row with one prime missing";
                refused(checkCubicRow(form, r.q, {gens.begin() + 1, gens.end()}, out, error));
                auto extra = gens;  // an associate as an extra prime
                extra.push_back(cubicMul(form, gens[0], u));
                what = "a row with an associate as an extra prime";
                refused(checkCubicRow(form, r.q, extra, out, error));
                auto a = gens;  // an associate in place: the same prime, the same label
                a[0] = cubicMul(form, gens[0], u);
                const bool ok = checkCubicRow(form, r.q, a, out, error);
                CHECK(ok && out == expected(r));
                assoc += ok;
            }
            what = "a row with one generator repeated";
            if (gens.size() > 1) refused(checkCubicRow(form, r.q, std::vector<CubicElement>(gens.size(), gens[0]), out, error));
        }
        std::string error;
        {  // the form changed
            auto c = f.cert;
            c.form.b += 1;
            what = "a changed form";
            refused(verify(c, error));
        }
        {  // the factorization changed
            auto c = f.cert;
            c.factors.back().second += 1;
            what = "a changed factorization";
            refused(verify(c, error));
        }
        if (!f.cert.generators.empty()) {
            auto c = f.cert;  // one generator missing
            c.generators.pop_back();
            what = "a certificate with one generator missing";
            refused(verify(c, error));
            c = f.cert;  // one generator twice
            c.generators.insert(c.generators.begin(), c.generators.front());
            what = "a certificate with one generator twice";
            refused(verify(c, error));
            c = f.cert;  // an associate in place is fine
            c.generators[0].g = cubicMul(form, c.generators[0].g, u);
            const bool ok = verify(c, error);
            CHECK(ok);
            assoc += ok;
        }
        for (const auto& r : f.rows)  // a generator for a prime above the bound
            if (!r.primes.empty() && cubicMinkowskiBelow(f.d, r.q)) {
                auto c = f.cert;
                c.generators.push_back({r.q, r.primes[0].g});
                what = "a generator above the bound";
                refused(verify(c, error));
                break;
            }
        {  // a unit that is not one, and a unit missing
            auto c = f.cert;
            c.units[0][0] += 1;  // often still a unit in small fields; then it must be accepted
            what = "a unit that is not one";
            if (abs(cubicNorm(form, c.units[0])) != 1) refused(verify(c, error));
            c = f.cert;
            c.units.pop_back();
            what = "a unit missing";
            refused(verify(c, error));
        }
    }
    std::printf("corrupt: %zu of %zu tampered rows and certificates refused, %zu associates accepted, %d failures\n", caught,
                tried, assoc, failures);
}

// ---- wire: encodings, recorded rows (one generator derived) and R7 segments
std::vector<CubicElement> recordedOf(const Row& r, CubicRowType t) {
    std::vector<RowPrime> ps = r.primes;
    std::sort(ps.begin(), ps.end(), [](const RowPrime& x, const RowPrime& y) { return x.label < y.label; });
    switch (t) {
    case CubicRowType::Inert: return {};
    case CubicRowType::Split: return {ps[0].g, ps[1].g};
    case CubicRowType::Ramified2:
        for (const auto& p : ps)
            if (p.e == 2) return {p.g};
        return {};
    default: return {ps[0].g};
    }
}

void wire(const Vectors& v) {
    std::size_t certs = 0, rows_n = 0, derived = 0, segs = 0, assets = 0, refused_n = 0, tried = 0;
    const char* what = "";
    const Field* cur = nullptr;
    auto refused = [&](bool ok) {
        ++tried;
        refused_n += !ok;
        if (ok) { std::printf("  accepted: %s in D = %s\n", what, cur->d.get_str().c_str()); CHECK(false); }
    };
    const CertificateLimits cl = limits();
    for (const auto& f : v.fields) {
        cur = &f;
        const CubicForm& form = f.cert.form;
        // the certificate on the wire
        const Bytes b = encode(f.cert);
        CubicCertificate back;
        std::string error;
        CHECK(decode(b, back, cl, error) && back == f.cert);
        ++certs;
        Bytes t = b;
        t.pop_back();
        what = "a truncated certificate";
        refused(decode(t, back, cl, error));
        t = b;
        t.push_back(0);
        what = "a certificate with a trailing byte";
        refused(decode(t, back, cl, error));
        t = b;
        t[1] = 1;  // the type byte
        what = "a certificate of another type";
        refused(decode(t, back, cl, error));
        // recorded rows
        for (const auto& r : f.rows) {
            const CubicRowType ty = cubicRowType(form, r.q);
            CHECK(r.primes.size() == (ty == CubicRowType::Inert ? 0u : ty == CubicRowType::Split ? 3u : ty == CubicRowType::Ramified2 ? 2u : 1u));
            const auto rec = recordedOf(r, ty);
            std::vector<CubicRowPrime> out;
            const bool ok = expandCubicRow(form, r.q, ty, rec, out, error);
            if (!ok) std::printf("  row %s in %s: %s\n", r.q.get_str().c_str(), f.d.get_str().c_str(), error.c_str());
            CHECK(ok && out == assetOrder(r));
            ++rows_n;
            derived += r.primes.size() - rec.size();
            if (ty == CubicRowType::Split) {
                what = "a split row in the wrong order";
                refused(expandCubicRow(form, r.q, ty, {rec[1], rec[0]}, out, error));
                auto ps = r.primes;
                std::sort(ps.begin(), ps.end(), [](const RowPrime& x, const RowPrime& y) { return x.label < y.label; });
                what = "a split row omitting the smallest prime";
                refused(expandCubicRow(form, r.q, ty, {ps[1].g, ps[2].g}, out, error));
                what = "a split row with all three";
                refused(expandCubicRow(form, r.q, ty, {ps[0].g, ps[1].g, ps[2].g}, out, error));
            }
            if (ty == CubicRowType::Ramified2)
                for (const auto& p : r.primes)
                    if (p.e == 1) {
                        what = "a P^2 Q row recording Q";
                        refused(expandCubicRow(form, r.q, ty, {p.g}, out, error));
                    }
            if (ty != CubicRowType::Inert) {
                what = "a row recorded as inert";
                refused(expandCubicRow(form, r.q, CubicRowType::Inert, {}, out, error));
            }
        }
        // R7 segments over the vectors' rows, which are the primes from 2 on
        const auto& P = chainPrimes();
        bool consecutive = true;
        for (std::size_t k = 0; k < f.rows.size(); ++k) consecutive = consecutive && f.rows[k].q == P[k];
        CHECK(consecutive);
        const SegmentLimits L{4, 8, 4096};
        const std::vector<Integer> frontier(P.begin(), P.begin() + static_cast<std::ptrdiff_t>(f.rows.size()));
        std::size_t k0 = 0;
        while (k0 < f.rows.size()) {
            CubicSegment sg;
            sg.ring_id = cubicRingId(form);
            sg.start = P[k0];
            std::uint64_t paid = 0;
            std::size_t k = k0, want = 0;
            bool complete = false;
            for (; k < f.rows.size(); ++k) {
                const CubicRowType ty = cubicRowType(form, P[k]);
                sg.rows.push_back(ty);
                if (ty != CubicRowType::Inert) {
                    for (const auto& g : recordedOf(f.rows[k], ty)) sg.generators.push_back(g);
                    want += f.rows[k].primes.size();
                    if (++paid == L.paid_rows) { complete = true; break; }
                } else if (paid > 0 || k - k0 + 1 == L.inert_rows) {
                    complete = true;
                    break;
                }
            }
            if (!complete) break;  // the last one would run past these rows
            const std::vector<Integer> from(frontier.begin() + static_cast<std::ptrdiff_t>(k0), frontier.end());
            std::vector<CubicRingPrime> out;
            const bool ok = checkCubicSegment(form, 7, sg, from, L, out, error);
            if (!ok) std::printf("  segment from %s in %s: %s\n", sg.start.get_str().c_str(), f.d.get_str().c_str(), error.c_str());
            CHECK(ok && out.size() == want);
            CubicSegment back2;
            CHECK(decode(encode(sg), back2, L, 4096, error) && back2 == sg);
            ++segs;
            assets += out.size();
            if (!sg.generators.empty()) {
                auto x = sg;
                x.generators.pop_back();
                what = "a segment with a generator missing";
                refused(checkCubicSegment(form, 7, x, from, L, out, error));
                x = sg;
                x.generators.push_back(sg.generators.front());
                what = "a segment with an extra generator";
                refused(checkCubicSegment(form, 7, x, from, L, out, error));
            }
            {
                auto x = sg;
                x.rows.push_back(CubicRowType::Inert);
                what = "a segment that continues past its end";
                refused(checkCubicSegment(form, 7, x, from, L, out, error));
                x = sg;
                x.ring_id[0] ^= 1;
                what = "a segment for another ring";
                refused(checkCubicSegment(form, 7, x, from, L, out, error));
                x = sg;
                x.rows[0] = x.rows[0] == CubicRowType::Inert ? CubicRowType::Partial : CubicRowType::Inert;
                what = "a segment with a wrong row type";
                refused(checkCubicSegment(form, 7, x, from, L, out, error));
                const Bytes e = encode(sg);
                Bytes y = e;
                y.push_back(0);
                what = "a segment with a trailing byte";
                refused(decode(y, back2, L, 4096, error));
            }
            k0 = k + 1;
        }
    }
    std::printf("wire: %zu certificates round trip; %zu rows, %zu generators derived instead of recorded; %zu segments, %zu new ring primes; %zu of %zu tampered refused; %d failures\n",
                certs, rows_n, derived, segs, assets, refused_n, tried, failures);
}

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// ---- mine: the miner's generator search against PARI, then far beyond the vectors
void mine(const Vectors& v) {
    std::size_t rows_n = 0, far = 0, far_paid = 0;
    double t_rows = 0, t_far = 0;
    for (const auto& f : v.fields) {
        std::string error;
        for (const auto& r : f.rows) {
            CubicRowType t;
            std::vector<CubicElement> rec;
            const double t0 = now();
            const bool ok = cubicMineRow(f.cert, r.q, t, rec, error);
            t_rows += now() - t0;
            if (!ok) std::printf("  mine %s in %s: %s\n", r.q.get_str().c_str(), f.d.get_str().c_str(), error.c_str());
            CHECK(ok && t == cubicRowType(f.cert.form, r.q));
            std::vector<CubicRowPrime> out;
            CHECK(ok && expandCubicRow(f.cert.form, r.q, t, rec, out, error) && out == assetOrder(r));
            ++rows_n;
        }
        for (const char* start : {"1000000000", "1000000000000"}) {
            Integer q(start);
            for (int i = 0; i < 6; ++i) {
                mpz_nextprime(q.get_mpz_t(), q.get_mpz_t());
                CubicRowType t;
                std::vector<CubicElement> rec;
                const double t0 = now();
                const bool ok = cubicMineRow(f.cert, q, t, rec, error);
                t_far += now() - t0;
                if (!ok) std::printf("  mine %s in %s: %s\n", q.get_str().c_str(), f.d.get_str().c_str(), error.c_str());
                std::vector<CubicRowPrime> out;
                CHECK(ok && expandCubicRow(f.cert.form, q, t, rec, out, error));
                ++far;
                far_paid += t != CubicRowType::Inert;
            }
        }
    }
    std::printf("mine: %zu rows equal to PARI (%.3f ms each); %zu rows near 1e9 and 1e12 checked, %zu paid (%.3f ms each); %d failures\n",
                rows_n, 1000 * t_rows / static_cast<double>(rows_n), far, far_paid, 1000 * t_far / static_cast<double>(far), failures);
}

// ---- bench, and the length cap measured (not enforced)
void bench(const Vectors& v) {
    using clock = std::chrono::steady_clock;
    double cert_ms = 0, row_ms = 0;
    std::size_t rows_n = 0;
    std::map<unsigned, std::size_t> within;
    std::size_t gens = 0;
    for (const auto& f : v.fields) {
        std::string error;
        auto t0 = clock::now();
        (void)verify(f.cert, error);
        const double ms = std::chrono::duration<double, std::milli>(clock::now() - t0).count();
        cert_ms += ms;
        if (abs(f.d) > 10000)
            std::printf("  D = %s: certificate %.1f ms, %zu generators, %zu rows\n", f.d.get_str().c_str(), ms,
                        f.cert.generators.size(), f.rows.size());
        for (const auto& r : f.rows) {
            std::vector<CubicRowPrime> out;
            t0 = clock::now();
            (void)checkCubicRow(f.cert.form, r.q, generatorsOf(r), out, error);
            row_ms += std::chrono::duration<double, std::milli>(clock::now() - t0).count();
            ++rows_n;
            for (const auto& p : r.primes) {
                ++gens;
                for (unsigned m : {0u, 1u, 2u}) within[m] += cubicWithinLengthCap(f.cert.form, f.cert.units, r.q, p.g, m);
            }
        }
    }
    std::printf("bench: %.2f ms per certificate, %.3f ms per row\n", cert_ms / v.fields.size(), row_ms / rows_n);
    std::printf("length cap: of %zu row generators, within it with margin 0: %zu, 1: %zu, 2: %zu\n", gens, within[0],
                within[1], within[2]);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) { std::printf("usage: %s fields|nonpid|forms|rows|corrupt|wire|mine|bench VECTORS\n", argv[0]); return 2; }
    const std::string mode = argv[1];
    const Vectors v = load(argv[2]);
    if (mode == "fields") fields(v);
    else if (mode == "nonpid") nonpid(v);
    else if (mode == "forms") formsTest(v);
    else if (mode == "rows") rows(v);
    else if (mode == "corrupt") corrupt(v);
    else if (mode == "wire") wire(v);
    else if (mode == "mine") mine(v);
    else if (mode == "bench") bench(v);
    else { std::printf("unknown mode %s\n", mode.c_str()); return 2; }
    if (failures) { std::printf("FAILED %s: %d\n", mode.c_str(), failures); return 1; }
    std::printf("PASS %s\n", mode.c_str());
    return 0;
}
