// primechain-next-curves: the curve service (docs/curve-service.md).
//
// Reads blocks from a follower's query socket, recomputes what the chain does not store (each height's
// field prime q, each curve's a and b) with the validators' own curve work code, checks every item
// again, and keeps the results and running statistics in its own directory. Nothing here runs in a
// validator or a follower, holds a key, or sends anything to the chain.
//
//   update --query SOCK --network ID --data DIR [--max N]   new blocks since the last run, then curves.json
//   block H --data DIR                                        one block's stored result
//
// Files in DIR:
//   blocks-NNNN.jsonl   one line per block with curve work, heights NNNN*10000 .. NNNN*10000+9999 (the public
//                       data set: q, the miner, and per curve its index, a, b, trace, point, N and factors)
//   factors.fp          8-byte fingerprints of the distinct factor primes seen (sorted on load; on disk, so
//                       memory stays at 8 bytes a prime)
//   state.json          the last height done, the statistics, and the lengths of the files above (a run that
//                       stops half way is cut back to them on the next start)
//   curves.json         for the page: the latest blocks in full and the statistics
#include "client.hpp"
#include "primechain_next/curvework.hpp"
#include "primechain_next/keyfile.hpp"
#include "primechain_next/merkle.hpp"
#include "primechain_next/model.hpp"
#include "primechain_next/parameters.hpp"
#include "primechain_next/query.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <unordered_set>
#include <vector>

using namespace primechain;
using namespace primechain::next;
using primechain::next::client::ask;
namespace fs = std::filesystem;

namespace {

std::map<std::string, std::string> g;
std::vector<std::string> args;
std::string opt(const std::string& k) { return g.count(k) ? g.at(k) : ""; }

constexpr std::size_t kHistogramBins = 40;  // t / (2 sqrt q) in [-1, 1]
constexpr std::uint64_t kSeriesStep = 500;  // a point of the growth series every 500 heights
constexpr std::size_t kLatest = 12;         // blocks shown in full in curves.json
constexpr std::uint64_t kFileHeights = 10000;

int usage() {
    std::cerr << "usage: primechain-next-curves update --query SOCK --network ID --data DIR [--max N (100000)]\n"
                 "       primechain-next-curves block H --data DIR\n";
    return 64;
}

// ---------------------------------------------------------------- the statistics, kept in state.json

struct Stats {
    std::uint64_t last_height{0};  // every block up to here is done
    std::uint64_t blocks{0}, curves{0}, failed{0}, factors{0}, distinct{0};
    std::string largest_factor{"0"};
    unsigned largest_bits{0};
    std::vector<std::uint64_t> histogram = std::vector<std::uint64_t>(kHistogramBins, 0);
    std::map<unsigned, std::uint64_t> by_bits;  // field size -> curves
    std::vector<std::array<std::uint64_t, 4>> series;  // height, curves, distinct factor primes, field bits
    std::uint64_t data_bytes{0}, fp_bytes{0};  // lengths of the current blocks file and of factors.fp
    std::uint64_t data_file{0};                // which blocks file data_bytes refers to
};

// A small reader for the flat state.json this program writes (numbers, one string, arrays of numbers).
bool readState(const std::string& path, Stats& s) {
    std::ifstream f(path);
    if (!f) return false;
    std::stringstream b;
    b << f.rdbuf();
    const std::string t = b.str();
    auto num = [&](const std::string& key, std::uint64_t& out) {
        const auto at = t.find("\"" + key + "\":");
        if (at == std::string::npos) return;
        out = std::stoull(t.substr(at + key.size() + 3));
    };
    num("last_height", s.last_height);
    num("blocks", s.blocks);
    num("curves", s.curves);
    num("failed", s.failed);
    num("factors", s.factors);
    num("distinct", s.distinct);
    num("data_bytes", s.data_bytes);
    num("fp_bytes", s.fp_bytes);
    num("data_file", s.data_file);
    std::uint64_t lb = 0;
    num("largest_bits", lb);
    s.largest_bits = static_cast<unsigned>(lb);
    if (const auto at = t.find("\"largest_factor\":\""); at != std::string::npos) {
        const auto start = at + 18;
        s.largest_factor = t.substr(start, t.find('"', start) - start);
    }
    auto list = [&](const std::string& key) {
        std::vector<std::uint64_t> out;
        const auto at = t.find("\"" + key + "\":[");
        if (at == std::string::npos) return out;
        std::size_t i = at + key.size() + 4;
        int depth = 1;  // read to the matching bracket: series and by_bits are lists of lists
        while (i < t.size() && depth > 0) {
            if (t[i] == '[') {
                ++depth;
                ++i;
            } else if (t[i] == ']') {
                --depth;
                ++i;
            } else if (std::isdigit(static_cast<unsigned char>(t[i]))) {
                std::size_t used = 0;
                out.push_back(std::stoull(t.substr(i), &used));
                i += used;
            } else {
                ++i;
            }
        }
        return out;
    };
    const auto h = list("histogram");
    if (h.size() == kHistogramBins) s.histogram = h;
    const auto bb = list("by_bits");  // pairs
    for (std::size_t i = 0; i + 1 < bb.size(); i += 2) s.by_bits[static_cast<unsigned>(bb[i])] = bb[i + 1];
    const auto se = list("series");  // groups of 4
    for (std::size_t i = 0; i + 3 < se.size(); i += 4) s.series.push_back({se[i], se[i + 1], se[i + 2], se[i + 3]});
    return true;
}

std::string statsJson(const Stats& s) {
    std::ostringstream o;
    o << "{\"last_height\":" << s.last_height << ",\"blocks\":" << s.blocks << ",\"curves\":" << s.curves << ",\"failed\":" << s.failed
      << ",\"factors\":" << s.factors << ",\"distinct\":" << s.distinct << ",\"largest_factor\":\"" << s.largest_factor
      << "\",\"largest_bits\":" << s.largest_bits << ",\"histogram\":[";
    for (std::size_t i = 0; i < s.histogram.size(); ++i) o << (i ? "," : "") << s.histogram[i];
    o << "],\"by_bits\":[";
    bool first = true;
    for (const auto& [bits, n] : s.by_bits) {
        o << (first ? "" : ",") << "[" << bits << "," << n << "]";
        first = false;
    }
    o << "],\"series\":[";
    for (std::size_t i = 0; i < s.series.size(); ++i)
        o << (i ? "," : "") << "[" << s.series[i][0] << "," << s.series[i][1] << "," << s.series[i][2] << "," << s.series[i][3] << "]";
    o << "],\"data_bytes\":" << s.data_bytes << ",\"fp_bytes\":" << s.fp_bytes << ",\"data_file\":" << s.data_file << "}";
    return o.str();
}

bool writeFile(const std::string& path, const std::string& text) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        if (!(f << text)) return false;
    }
    std::error_code ec;
    fs::rename(tmp, path, ec);
    return !ec;
}

std::string dataFile(const std::string& dir, std::uint64_t n) {
    char name[32];
    std::snprintf(name, sizeof name, "blocks-%04llu.jsonl", static_cast<unsigned long long>(n));
    return dir + "/" + name;
}

std::uint64_t fingerprint(const Integer& p) {
    const std::string s = p.get_str();
    const Hash256 h = sha3(Bytes(s.begin(), s.end()));
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v = (v << 8) | h[static_cast<std::size_t>(i)];
    return v;
}

// ---------------------------------------------------------------- one block

template <class A>
std::optional<A> askFor(const query::Request& r, std::string& error) {
    bool refused = false;
    const auto a = ask(opt("query"), opt("network"), r, error, refused, 60);
    if (!a) return std::nullopt;
    if (const auto* x = std::get_if<A>(&*a)) return *x;
    error = "the follower answered with the wrong type";
    return std::nullopt;
}

u128 valueAt(const std::vector<std::pair<std::uint64_t, u128>>& history, std::uint64_t h) {
    u128 v = 0;
    for (const auto& [from, value] : history)
        if (from <= h) v = value;
    return v;
}

// The line for one block (empty if it has no curve work), and its effect on the statistics.
std::string processBlock(const Block& b, unsigned bits, std::uint32_t count, Stats& s, std::unordered_set<std::uint64_t>& seen,
                         std::vector<std::uint64_t>& new_fps) {
    if (!b.prime || b.prime->curve_items.empty()) return "";
    const auto& items = b.prime->curve_items;
    const Integer q = curvework::fieldPrime(curvework::fieldSeed(b.header.network_id, b.header.previous_hash), bits);
    const auto seed = curvework::curveSeed(b.header.network_id, b.header.previous_hash, b.prime->provider);
    std::string why;
    const bool block_ok = curvework::checkBlock(seed, q, curvework::Params{bits, count}, items, why);
    const double two_root_q = 2.0 * std::sqrt(q.get_d());
    std::ostringstream o;
    o << "{\"h\":" << b.header.height << ",\"q\":\"" << q.get_str() << "\",\"bits\":" << bits << ",\"by\":\"" << b.prime->provider
      << "\",\"ok\":" << (block_ok ? "true" : "false") << ",\"items\":[";
    ++s.blocks;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& it = items[i];
        Integer a, c;
        curvework::curveCoefficients(seed, it.index, q, a, c);
        const bool ok = curvework::checkItem(seed, q, it, why);
        const Integer t = it.traceNegative ? Integer(-it.trace) : it.trace;
        const Integer n = q + 1 - t;
        ++s.curves;
        if (!ok) ++s.failed;
        ++s.by_bits[bits];
        const double x = t.get_d() / two_root_q;
        const auto bin = static_cast<std::size_t>(std::clamp((x + 1.0) / 2.0 * kHistogramBins, 0.0, kHistogramBins - 1.0));
        ++s.histogram[bin];
        o << (i ? "," : "") << "{\"i\":" << it.index << ",\"a\":\"" << a.get_str() << "\",\"b\":\"" << c.get_str() << "\",\"t\":\""
          << t.get_str() << "\",\"x\":\"" << it.x.get_str() << "\",\"y\":\"" << it.y.get_str() << "\",\"n\":\"" << n.get_str()
          << "\",\"f\":[";
        for (std::size_t k = 0; k < it.factors.size(); ++k) {
            const auto& f = it.factors[k];
            o << (k ? "," : "") << "[\"" << f.prime.get_str() << "\"," << f.exponent << "]";
            ++s.factors;
            const std::uint64_t fp = fingerprint(f.prime);
            if (seen.insert(fp).second) {
                ++s.distinct;
                new_fps.push_back(fp);
            }
            const unsigned fb = static_cast<unsigned>(mpz_sizeinbase(f.prime.get_mpz_t(), 2));
            if (f.prime > Integer(s.largest_factor)) {
                s.largest_factor = f.prime.get_str();
                s.largest_bits = fb;
            }
        }
        o << "],\"ok\":" << (ok ? "true" : "false") << "}";
    }
    o << "]}";
    return o.str();
}

// ---------------------------------------------------------------- update

int update() {
    const std::string dir = opt("data");
    if (dir.empty() || opt("query").empty() || opt("network").empty()) return usage();
    std::uint64_t max_blocks = 100000;
    if (!opt("max").empty()) max_blocks = std::stoull(opt("max"));
    fs::create_directories(dir);
    Stats s;
    readState(dir + "/state.json", s);
    // Cut back what a stopped run left beyond the last state written.
    std::error_code ec;
    if (fs::exists(dataFile(dir, s.data_file)) && fs::file_size(dataFile(dir, s.data_file)) > s.data_bytes)
        fs::resize_file(dataFile(dir, s.data_file), s.data_bytes, ec);
    for (std::uint64_t n = s.data_file + 1; fs::exists(dataFile(dir, n)); ++n) fs::remove(dataFile(dir, n), ec);
    if (fs::exists(dir + "/factors.fp") && fs::file_size(dir + "/factors.fp") > s.fp_bytes)
        fs::resize_file(dir + "/factors.fp", s.fp_bytes, ec);
    std::unordered_set<std::uint64_t> seen;
    {
        std::ifstream f(dir + "/factors.fp", std::ios::binary);
        std::uint64_t v = 0;
        while (f.read(reinterpret_cast<char*>(&v), sizeof v)) seen.insert(v);
    }
    std::string error;
    const auto gov = askFor<query::GovernanceAnswer>(query::GovernanceRequest{}, error);
    if (!gov) {
        std::cerr << "curves: " << error << "\n";
        return 2;
    }
    std::vector<std::pair<std::uint64_t, u128>> bits_history, count_history;
    for (const auto& p : gov->params) {
        if (p.id == static_cast<std::uint32_t>(Param::CurveWorkBits)) bits_history = p.history;
        if (p.id == static_cast<std::uint32_t>(Param::CurveWorkItems)) count_history = p.history;
    }
    const std::uint64_t tip = gov->height;
    std::deque<std::string> latest;  // the newest lines, for curves.json
    {  // the newest lines already on disk
        std::ifstream f(dataFile(dir, s.data_file));
        std::string line;
        while (std::getline(f, line))
            if (!line.empty()) {
                latest.push_back(line);
                if (latest.size() > kLatest) latest.pop_front();
            }
    }
    std::uint64_t done = 0;
    std::ofstream data;
    std::ofstream fps(dir + "/factors.fp", std::ios::binary | std::ios::app);
    for (std::uint64_t h = s.last_height + 1; h <= tip && done < max_blocks; ++h, ++done) {
        const auto a = askFor<query::BlockAnswer>(query::BlockRequest{h, {}, true}, error);
        Block b;
        if (!a || !a->full || !decode(a->block, b, Limits{}, error)) {
            std::cerr << "curves: block " << h << ": " << error << "\n";
            break;
        }
        const unsigned bits = static_cast<unsigned>(valueAt(bits_history, h));
        const auto count = static_cast<std::uint32_t>(valueAt(count_history, h));
        std::vector<std::uint64_t> new_fps;
        const std::string line = processBlock(b, bits, count, s, seen, new_fps);
        if (!line.empty()) {
            const std::uint64_t file = h / kFileHeights;
            if (file != s.data_file || !data.is_open()) {
                if (data.is_open()) data.close();
                if (file != s.data_file) {
                    s.data_file = file;
                    s.data_bytes = fs::exists(dataFile(dir, file)) ? fs::file_size(dataFile(dir, file)) : 0;
                }
                data.open(dataFile(dir, file), std::ios::app);
            }
            data << line << "\n";
            s.data_bytes += line.size() + 1;
            latest.push_back(line);
            if (latest.size() > kLatest) latest.pop_front();
        }
        for (const std::uint64_t fp : new_fps) fps.write(reinterpret_cast<const char*>(&fp), sizeof fp);
        s.fp_bytes += new_fps.size() * 8;
        s.last_height = h;
        if (h % kSeriesStep == 0) s.series.push_back({h, s.curves, s.distinct, bits});
        if (done % 1000 == 999) {  // keep the state close behind, so a stop loses little
            data.flush();
            fps.flush();
            writeFile(dir + "/state.json", statsJson(s));
        }
    }
    data.close();
    fps.close();
    if (!writeFile(dir + "/state.json", statsJson(s))) {
        std::cerr << "curves: cannot write state.json\n";
        return 1;
    }
    std::ostringstream page;
    page << "{\"network\":\"" << opt("network") << "\",\"height\":" << s.last_height << ",\"tip\":" << tip
         << ",\"stats\":" << statsJson(s) << ",\"latest\":[";
    for (std::size_t i = 0; i < latest.size(); ++i) page << (i ? "," : "") << latest[latest.size() - 1 - i];
    page << "]}\n";
    if (!writeFile(dir + "/curves.json", page.str())) {
        std::cerr << "curves: cannot write curves.json\n";
        return 1;
    }
    std::cout << "curves: " << done << " block(s), at height " << s.last_height << " of " << tip << "; " << s.curves << " curves, "
              << s.failed << " failed, " << s.distinct << " distinct factor primes\n";
    return 0;
}

int block() {
    if (args.empty() || opt("data").empty()) return usage();
    const std::uint64_t h = std::stoull(args[0]);
    std::ifstream f(dataFile(opt("data"), h / kFileHeights));
    std::string line, want = "{\"h\":" + std::to_string(h) + ",";
    while (std::getline(f, line))
        if (line.rfind(want, 0) == 0) {
            std::cout << line << "\n";
            return 0;
        }
    std::cerr << "curves: no curve work stored for height " << h << "\n";
    return 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    const std::string command = argv[1];
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a.rfind("--", 0) != 0) {
            args.push_back(a);
            continue;
        }
        if (i + 1 >= argc) return usage();
        g[a.substr(2)] = argv[++i];
    }
    try {
        if (command == "update") return update();
        if (command == "block") return block();
    } catch (const std::exception& e) {
        std::cerr << "curves: " << e.what() << "\n";
        return 1;
    }
    return usage();
}
