// The wallet gateway (docs/wallet-gateway.md): one HTTP/JSON answer per wallet screen, for clients
// that do not run on the machine with the node.
//
// A thin client can reach a node's public port, where it can ask for an account a page at a time and
// little else. Everything a wallet screen wants -- status, history with a running balance, a block --
// is answered only over a follower's local query socket. This program joins the two: it asks the
// follower (and, for submissions only, a node), and answers HTTP.
//
// Three rules, from the design note:
//   * It holds no key and signs nothing. A client signs; this relays the finished bytes.
//   * It reads no chain of its own. Every fact comes from the follower's or the node's own answer,
//     and is written out by the JSON writers the explorer uses (json_out.hpp), so the two cannot drift.
//   * It logs no address. An address is a user's identity; a gateway that logs them is a surveillance
//     point. The log line shows the route, not who asked about whom (--log-addresses turns this off,
//     for a gateway an operator runs for themselves alone).
//
// It binds 127.0.0.1 by default and speaks plain HTTP: the public name, the certificate and the rate
// limit belong to a reverse proxy in front of it, not in here.
#include "client.hpp"
#include "json_out.hpp"

#include "primechain_next/keyfile.hpp"
#include "primechain_next/keys.hpp"
#include "primechain_next/parameters.hpp"
#include "primechain_next/query.hpp"
#include "primechain_next/wire.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace primechain::next;
using namespace primechain::next::client;

namespace {

// ------------------------------------------------------------------ options

std::map<std::string, std::string> g;
std::string opt(const std::string& k) { return g.count(k) ? g.at(k) : ""; }
bool flag(const std::string& k) { return opt(k) == "1"; }

std::string network, query_path, listen_host = "127.0.0.1";
std::uint16_t listen_port = 8640;
std::vector<Endpoint> nodes;
double timeout_s = 15;
std::size_t max_body = 4u << 20;   // decodeFrame enforces the real per-type limit; this only caps the read
int max_connections = 16;
bool log_addresses = false;
std::atomic<int> open_connections{0};

int usage() {
    std::cerr << "usage: primechain-next-gateway --query PATH --network ID [--connect HOST:PORT ...]\n"
                 "  --listen HOST:PORT    where to listen (default 127.0.0.1:8640; a proxy in front does TLS)\n"
                 "  --query PATH          a follower's query.sock (index = true)\n"
                 "  --network ID          the network id, e.g. pcnext-testnet-9\n"
                 "  --connect HOST:PORT   a node's public port, for submissions (repeatable; reads need none)\n"
                 "  --timeout S           how long one upstream request may take (default 15)\n"
                 "  --max-connections N   requests served at once (default 16)\n"
                 "  --max-body N          largest request body in bytes (default 4194304)\n"
                 "  --log-addresses       log full routes, addresses included (off by default)\n";
    return 64;
}

// ------------------------------------------------------------------ replies

struct Reply {
    int code = 200;
    std::string body;
    std::string type = "application/json";
};
Reply jsonReply(const std::string& body) { return {200, body, "application/json"}; }
Reply fail(int code, const std::string& message) { return {code, "{\"error\":" + js(message) + "}\n", "application/json"}; }

// ------------------------------------------------------------------ upstream

// One request to the follower's query socket, as the explorer asks it.
template <class A>
std::optional<A> askFor(const query::Request& r, Reply& error_out) {
    std::string error;
    bool refused = false;
    const auto a = ask(query_path, network, r, error, refused, timeout_s);
    if (!a) {
        error_out = fail(refused ? 400 : 502, error.empty() ? "the follower did not answer" : error);
        return std::nullopt;
    }
    if (const auto* x = std::get_if<A>(&*a)) return *x;
    error_out = fail(502, "the follower answered with the wrong kind of answer");
    return std::nullopt;
}

// A connection to one of the nodes given by --connect. Each request opens its own: a Connection is not
// shared between threads, and a loopback connection costs nothing.
bool openNode(Connection& conn, Reply& error_out) {
    if (nodes.empty()) {
        error_out = fail(501, "this gateway was started without --connect, so it cannot submit");
        return false;
    }
    std::string error;
    conn.quiet = true;
    if (!conn.openAny(nodes, "", timeout_s, error)) {
        error_out = fail(502, "no node answered: " + error);
        return false;
    }
    return true;
}

// The parameter values in force at the follower's height, for decoding a submitted frame with the same
// limits the node will use. Falls back to the built-in defaults when governance cannot be read.
ParameterValues liveParameters() {
    Reply ignored;
    const auto a = askFor<query::GovernanceAnswer>(query::GovernanceRequest{}, ignored);
    if (!a) return defaultParameters();
    ParameterValues values = defaultParameters();
    for (const auto& p : a->params) {
        u128 value{};
        bool found = false;
        for (const auto& [from, v] : p.history)
            if (from <= a->height) { value = v; found = true; }
        if (found) values[p.id] = value;
    }
    return values;
}

std::vector<std::string> split(const std::string& s, char sep);

// An answer whose writer starts with its height, with that block's hash put beside it. The hash is asked
// for by that height, so the two belong together even if a block arrived in between.
Reply tippedReply(const std::string& json, std::uint64_t height) {
    query::BlockRequest r;
    r.height = height;
    Reply error_out;
    const auto a = askFor<query::BlockAnswer>(r, error_out);
    if (!a) return error_out;
    return jsonReply(withTip(json, height, a->summary.hash) + "\n");
}

// ------------------------------------------------------------------ handlers

Reply handleHealth() {
    std::ostringstream o;
    o << "{\"ok\":true,\"service\":\"primechain-next-gateway\",\"network\":" << js(network)
      << ",\"nodes\":" << nodes.size() << "}\n";
    return jsonReply(o.str());
}

Reply handleStatus() {
    Reply error_out;
    const auto s = askFor<query::StatusAnswer>(query::StatusRequest{}, error_out);
    if (!s) return error_out;

    wire::Header h;
    h.type = static_cast<std::uint8_t>(wire::Type::Status);
    h.body_bytes = static_cast<std::uint32_t>(s->status.size());
    wire::Message m;
    std::string error;
    const auto ctx = wire::makeContext(network, wire::kPublicPort, defaultParameters());
    std::optional<wire::Status> st;
    if (!s->status.empty() && wire::decodeBody(h, s->status, ctx, m, error) == wire::Refusal::None)
        if (const auto* x = std::get_if<wire::Status>(&m)) st = *x;

    std::ostringstream o;
    o << "{\"network\":" << js(network) << ",\"index_height\":" << s->index_height;
    if (st) {
        o << ",\"height\":" << st->height << ",\"tip\":" << js(st->tip) << ",\"genesis\":" << js(st->genesis)
          << ",\"build\":" << js(st->build) << ",\"chain_frontier\":" << js(st->chain_frontier)
          << ",\"accepted_frontier\":" << js(st->accepted_frontier) << ",\"curve_bits\":" << st->curve_bits
          << ",\"curve_items\":" << st->curve_items;
    }
    o << ",\"index_bytes\":" << s->index_bytes << ",\"index_memory_bytes\":" << s->memory_bytes
      << ",\"indexing\":" << (s->stopped.empty() ? "true" : "false");
    if (!s->stopped.empty()) o << ",\"stopped\":" << js(s->stopped);
    o << "}\n";
    return jsonReply(o.str());
}

// The summary of an account: every page is walked here, over a loopback connection, and only the
// totals are sent on. The founder's own address held 32,445 primes on 2026-12-31, which is 1.8 MB of
// holdings and 1.7 s of paging -- a phone must never be asked to carry that to show a balance. The
// holdings themselves are a separate, paged route below.
Reply handleAccount(const Address& address) {
    // docs/account-totals.md: the follower's index carries the totals, so a balance is one answer.
    // Before this it meant walking the public port a thousand holdings at a time: 46 round trips and
    // about four seconds for the founder's own address, growing with every ring prime issued.
    query::SummaryRequest r;
    r.address = address;
    Reply error_out;
    const auto a = askFor<query::SummaryAnswer>(r, error_out);
    if (!a) return error_out;

    std::uint64_t holding_count = 0;
    Amount main;
    for (const auto& x : a->rings) {
        holding_count += x.count;
        if (x.ring == 0) main = x.total;
    }

    std::ostringstream o;
    // `main_total` is the main chain alone; what the address holds in each ring is in `by_ring`, and
    // `holding_count` covers them all.
    o << "{\"address\":" << js(a->address) << ",\"height\":" << a->height << ",\"tip\":" << js(a->tip)
      << ",\"nonce\":" << a->nonce << ",\"next_nonce\":" << (a->nonce + 1)
      << ",\"key_registered\":" << (a->key_registered ? "true" : "false")
      << ",\"piece_fee\":" << a->piece_fee
      << ",\"holding_count\":" << holding_count << ",\"main_total\":" << js(main) << ",\"by_ring\":[";
    bool first = true;
    for (const auto& x : a->rings) {
        o << (first ? "" : ",") << "{\"ring\":" << x.ring << ",\"total\":" << js(x.total)
          << ",\"count\":" << x.count << "}";
        first = false;
    }
    o << "]}\n";
    return jsonReply(o.str());
}

// One page of holdings, in asset order: `after` is "ring,asset,index" from a previous answer's
// next. Also from the index now, so a page costs one round trip and nothing is walked twice.
Reply handleHoldings(const Address& address, const std::string& after, std::uint64_t page) {
    query::SummaryRequest r;
    r.address = address;
    r.holdings = true;
    r.page = page;
    if (!after.empty()) {
        const auto parts = split(after, ',');
        if (parts.size() != 3) return fail(400, "after wants \"ring,asset,index\"");
        query::Asset c;
        try {
            c.ring = std::stoull(parts[0]);
            c.q = Integer(parts[1]);
            c.index = static_cast<std::uint32_t>(std::stoul(parts[2]));
        } catch (const std::exception&) {
            return fail(400, "after wants \"ring,asset,index\" as whole numbers");
        }
        r.after = c;
    }
    Reply error_out;
    const auto a = askFor<query::SummaryAnswer>(r, error_out);
    if (!a) return error_out;

    const bool more = a->more && !a->holdings.empty();
    std::string next;
    if (more) {
        const auto& last = a->holdings.back().asset;
        next = std::to_string(last.ring) + "," + last.q.get_str() + "," + std::to_string(last.index);
    }
    std::ostringstream o;
    o << "{\"address\":" << js(a->address) << ",\"height\":" << a->height << ",\"tip\":" << js(a->tip)
      << pageJson(more, next) << ",\"holdings\":[";
    for (std::size_t i = 0; i < a->holdings.size(); ++i) {
        const auto& h = a->holdings[i];
        o << (i ? "," : "") << "{\"ring\":" << h.asset.ring << ",\"asset\":" << js(h.asset.q)
          << ",\"index\":" << h.asset.index << ",\"amount\":" << js(h.amount) << "}";
    }
    o << "]}\n";
    return jsonReply(o.str());
}

Reply handleHistory(const Address& address, std::uint64_t before, std::uint64_t page) {
    query::HistoryRequest r;
    r.address = address;
    r.before = before;
    r.page = page;
    Reply error_out;
    const auto a = askFor<query::HistoryAnswer>(r, error_out);
    if (!a) return error_out;

    return tippedReply(historyJson(address, *a), a->index_height);
}

Reply handleLatest(std::uint64_t count) {
    query::LatestRequest r;
    r.count = count;
    Reply error_out;
    const auto a = askFor<query::LatestAnswer>(r, error_out);
    if (!a) return error_out;
    std::ostringstream o;
    o << "{\"blocks\":[";
    for (std::size_t i = 0; i < a->blocks.size(); ++i) o << (i ? "," : "") << summaryJson(a->blocks[i]);
    o << "]}\n";
    return jsonReply(o.str());
}

Reply handleBlock(const std::string& which, bool full) {
    query::BlockRequest r;
    r.full = full;
    if (!which.empty() && std::all_of(which.begin(), which.end(), [](unsigned char c) { return std::isdigit(c); })) {
        if (which.size() > 19) return fail(400, "that height is not a number");
        r.height = std::stoull(which);
    } else {
        Bytes raw;
        if (which.size() != 64 || !unhex(which, raw) || raw.size() != 32) return fail(400, "give a height or a 64-character hash");
        std::copy(raw.begin(), raw.end(), r.hash.begin());
    }
    Reply error_out;
    const auto a = askFor<query::BlockAnswer>(r, error_out);
    if (!a) return error_out;
    if (!full) return jsonReply(summaryJson(a->summary) + "\n");
    Block b;
    std::string error;
    if (!decode(a->block, b, Limits{}, error)) return fail(502, "the block does not decode: " + error);
    return jsonReply(blockJson(*a, b) + "\n");
}

// The client signs; this forwards. The body is the frame the client's own encodeFrame produced, raw
// (application/octet-stream) or as hex (text/plain). Only a submission type is relayed: this is not an
// open door into the validator link.
bool isSubmission(wire::Type t) {
    const auto v = static_cast<std::uint8_t>(t);
    return v >= static_cast<std::uint8_t>(wire::Type::Range) && v <= static_cast<std::uint8_t>(wire::Type::Cash);
}

Reply handleSubmit(const std::string& content_type, const std::string& body) {
    Bytes frame;
    if (content_type.rfind("text/plain", 0) == 0) {
        std::string text;
        for (char c : body)
            if (!std::isspace(static_cast<unsigned char>(c))) text += c;
        if (!unhex(text, frame)) return fail(400, "the body is not hex");
    } else if (content_type.empty() || content_type.rfind("application/octet-stream", 0) == 0) {
        frame.assign(body.begin(), body.end());
    } else {
        return fail(415, "send the frame as application/octet-stream, or its hex as text/plain");
    }
    if (frame.empty()) return fail(400, "the body is empty");

    const auto ctx = wire::makeContext(network, wire::kPublicPort, liveParameters());
    wire::Message m;
    std::string error;
    const auto refusal = wire::decodeFrame(frame, ctx, m, error);
    if (refusal != wire::Refusal::None)
        return fail(400, std::string("the frame was refused: ") + wire::refusalName(refusal) + (error.empty() ? "" : " (" + error + ")"));
    if (!isSubmission(wire::typeOf(m)))
        return fail(403, "only a submission may be relayed through this gateway");

    Reply error_out;
    Connection conn(network);
    if (!openNode(conn, error_out)) return error_out;
    const auto r = conn.submit(m, timeout_s, error);
    if (!r) return fail(502, "the node gave no verdict: " + error);

    std::ostringstream o;
    o << "{\"accepted\":" << (r->code == wire::ResultCode::Accepted ? "true" : "false") << ",\"result\":"
      << js(std::string(resultName(r->code))) << ",\"submission\":" << js(r->submission);
    if (!r->reason.empty()) o << ",\"reason\":" << js(r->reason);
    o << ",\"node\":" << js(conn.endpoint().text()) << "}\n";
    return jsonReply(o.str());
}

// ------------------------------------------------------------------ HTTP

double deadlineFromNow() { return seconds() + timeout_s; }

bool waitRead(int fd, double deadline) {
    const double left = deadline - seconds();
    if (left <= 0) return false;
    pollfd p{fd, POLLIN, 0};
    return ::poll(&p, 1, static_cast<int>(left * 1000)) > 0 && (p.revents & POLLIN);
}

bool readMore(int fd, std::string& buf, std::size_t cap, double deadline) {
    if (!waitRead(fd, deadline)) return false;
    char tmp[4096];
    const ssize_t n = ::recv(fd, tmp, sizeof tmp, 0);
    if (n <= 0) return false;
    if (buf.size() + static_cast<std::size_t>(n) > cap) return false;
    buf.append(tmp, static_cast<std::size_t>(n));
    return true;
}

void writeAll(int fd, const std::string& s) {
    std::size_t sent = 0;
    while (sent < s.size()) {
        const ssize_t n = ::send(fd, s.data() + sent, s.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) return;
        sent += static_cast<std::size_t>(n);
    }
}

const char* codeText(int code) {
    switch (code) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Payload Too Large";
        case 415: return "Unsupported Media Type";
        case 501: return "Not Implemented";
        case 502: return "Bad Gateway";
        case 503: return "Service Unavailable";
        default: return "Error";
    }
}

// Any origin may read: there is nothing here to protect with an origin. The gateway holds no key, keeps
// no session and has no cookie, so a browser page carries no authority to this service -- the reason a
// local wallet UI needs an origin check and this does not.
void respond(int fd, const Reply& r) {
    std::ostringstream o;
    o << "HTTP/1.1 " << r.code << " " << codeText(r.code) << "\r\n"
      << "Content-Type: " << r.type << "\r\n"
      << "Content-Length: " << r.body.size() << "\r\n"
      << "Access-Control-Allow-Origin: *\r\n"
      << "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
      << "Access-Control-Allow-Headers: Content-Type\r\n"
      << "Cache-Control: no-store\r\n"
      << "Connection: close\r\n\r\n"
      << r.body;
    writeAll(fd, o.str());
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}

std::uint64_t paramNumber(const std::map<std::string, std::string>& q, const std::string& key, std::uint64_t dflt) {
    const auto it = q.find(key);
    if (it == q.end() || it->second.empty() || it->second.size() > 19) return dflt;
    if (!std::all_of(it->second.begin(), it->second.end(), [](unsigned char c) { return std::isdigit(c); })) return dflt;
    return std::stoull(it->second);
}

// ------------------------------------------------------------------ step 3: the remaining reads

// The chain's money in one answer. The arithmetic is json_out.cpp's, the same the explorer prints, so
// a dashboard reading this and an operator reading the explorer cannot be told different things.
Reply handleSupply() {
    Reply error_out;
    const auto a = askFor<query::SupplyAnswer>(query::SupplyRequest{}, error_out);
    if (!a) return error_out;
    return tippedReply(supplyJson(*a), a->height);
}

// The rings, by number, paged: `after` is the last number of the previous page.
Reply handleRings(std::uint64_t after) {
    query::RingsRequest r;
    r.after = after;
    Reply error_out;
    const auto a = askFor<query::RingsAnswer>(r, error_out);
    if (!a) return error_out;
    return tippedReply(ringsJson(*a), a->height);
}

// Every parameter in force, with its whole history, and the proposals on chain.
Reply handleParameters() {
    Reply error_out;
    const auto a = askFor<query::GovernanceAnswer>(query::GovernanceRequest{}, error_out);
    if (!a) return error_out;
    return tippedReply(parametersJson(*a), a->height);
}

// An address's open notes (docs/reference-bank.md: notes belong to the wallet, beside holdings).
Reply handleNotes(const Address& address, const std::string& after) {
    query::NotesRequest r;
    r.address = address;
    if (!after.empty()) {
        Bytes raw;
        if (!unhex(after, raw) || raw.size() != 32) return fail(400, "after wants a note id, 32 bytes in hex");
        std::copy(raw.begin(), raw.end(), r.after.begin());
    }
    Reply error_out;
    const auto a = askFor<query::NotesAnswer>(r, error_out);
    if (!a) return error_out;
    return tippedReply(notesJson(*a), a->height);
}

// The banks. `address` empty asks for the list alone; given, the answer also carries that address's
// deposits at each bank and the redemptions it is waiting on. The address comes from the path, not a
// query parameter, so the no-address logging rule keeps covering it (loggedTarget).
Reply handleBanks(const Address& address, const std::string& after, bool full) {
    query::BanksRequest r;
    r.address = address;
    if (!after.empty()) {
        Bytes raw;
        if (!unhex(after, raw) || raw.size() != 32) return fail(400, "after wants a bank id, 32 bytes in hex");
        std::copy(raw.begin(), raw.end(), r.after.begin());
    }
    Reply error_out;
    const auto a = askFor<query::BanksAnswer>(r, error_out);
    if (!a) return error_out;
    return tippedReply(banksJson(*a, !address.empty(), full), a->height);
}

Reply route(const std::string& method, const std::string& target, const std::string& content_type, const std::string& body) {
    const auto cut = target.find('?');
    const std::string path = cut == std::string::npos ? target : target.substr(0, cut);
    std::map<std::string, std::string> q;
    if (cut != std::string::npos)
        for (const auto& pair : split(target.substr(cut + 1), '&')) {
            const auto eq = pair.find('=');
            if (eq != std::string::npos) q[pair.substr(0, eq)] = pair.substr(eq + 1);
            else if (!pair.empty()) q[pair] = "1";
        }

    auto seg = split(path, '/');  // "/v1/status" -> {"", "v1", "status"}
    if (!seg.empty() && seg.back().empty()) seg.pop_back();
    if (seg.size() < 3 || seg[0] != "" || seg[1] != "v1") return fail(404, "no such route; the API is under /v1/");

    const std::string& head = seg[2];
    const bool get = method == "GET";
    if (!get && method != "POST") return fail(405, "this route takes GET or POST");

    if (seg.size() == 3 && head == "health") return get ? handleHealth() : fail(405, "GET only");
    if (seg.size() == 3 && head == "status") return get ? handleStatus() : fail(405, "GET only");
    if (seg.size() == 3 && head == "latest") return get ? handleLatest(paramNumber(q, "count", 0)) : fail(405, "GET only");
    if (seg.size() == 4 && head == "block")
        return get ? handleBlock(seg[3], q.count("full") && q.at("full") != "0") : fail(405, "GET only");
    if (seg.size() == 3 && head == "supply") return get ? handleSupply() : fail(405, "GET only");
    if (seg.size() == 3 && head == "parameters") return get ? handleParameters() : fail(405, "GET only");
    if (seg.size() == 3 && head == "rings") {
        if (!get) return fail(405, "GET only");
        // A cursor must not fall back to the first page in silence: a client whose cursor got damaged
        // would then read page one for ever instead of being told. A limit like `count` may default;
        // a cursor may not, which is how /v1/account/{a}/holdings already treats its `after`.
        if (q.count("after") && paramNumber(q, "after", ~0ull) == ~0ull) return fail(400, "after wants a ring number");
        return handleRings(paramNumber(q, "after", 0));
    }
    if (seg.size() == 3 && head == "banks")
        return get ? handleBanks("", q.count("after") ? q.at("after") : "", q.count("full") && q.at("full") != "0")
                   : fail(405, "GET only");
    if (head == "submit" && seg.size() == 3)
        return method == "POST" ? handleSubmit(content_type, body) : fail(405, "POST only");

    if (head == "account" && seg.size() >= 4) {
        const Address address = seg[3];
        if (!isUserAddress(address)) return fail(400, "that is not an address of this chain");
        if (!get) return fail(405, "GET only");
        if (seg.size() == 4) return handleAccount(address);
        if (seg.size() == 5 && seg[4] == "history") {
            if (q.count("before") && paramNumber(q, "before", ~0ull) == ~0ull)
                return fail(400, "before wants the \"next\" of the previous page");
            return handleHistory(address, paramNumber(q, "before", 0), paramNumber(q, "limit", 0));
        }
        if (seg.size() == 5 && seg[4] == "holdings")
            // 1,000 a page by default, as the public port used to give, so a client that paged
            // through an account before sees the same page size now.
            return handleHoldings(address, q.count("after") ? q.at("after") : "",
                                  paramNumber(q, "limit", query::kMaxPage));
        if (seg.size() == 5 && seg[4] == "notes")
            return handleNotes(address, q.count("after") ? q.at("after") : "");
        if (seg.size() == 5 && seg[4] == "banks")
            return handleBanks(address, q.count("after") ? q.at("after") : "", q.count("full") && q.at("full") != "0");
        return fail(404, "no such route under an account");
    }
    return fail(404, "no such route");
}

// The log line: method, route and outcome. The address in an /v1/account route is replaced by "_"
// unless --log-addresses was given, so running a gateway does not build a record of who asked about whom.
std::string loggedTarget(const std::string& target) {
    if (log_addresses) return target;
    const auto cut = target.find('?');
    std::string path = cut == std::string::npos ? target : target.substr(0, cut);
    auto seg = split(path, '/');
    if (seg.size() >= 4 && seg[1] == "v1" && seg[2] == "account") seg[3] = "_";
    std::string out;
    for (std::size_t i = 1; i < seg.size(); ++i) out += "/" + seg[i];
    return out.empty() ? "/" : out;
}

void serveOne(int fd) {
    const double deadline = deadlineFromNow();
    std::string head;
    std::size_t end = std::string::npos;
    while (true) {
        end = head.find("\r\n\r\n");
        if (end != std::string::npos) break;
        if (head.size() > 16384 || !readMore(fd, head, 16384, deadline)) {
            if (!head.empty()) respond(fd, fail(400, "the request head is malformed or too large"));
            return;
        }
    }
    std::string body = head.substr(end + 4);
    const std::string lines = head.substr(0, end);

    const auto rows = split(lines, '\n');
    const auto first = split(rows.empty() ? "" : rows[0], ' ');
    if (first.size() < 2) { respond(fd, fail(400, "the request line is malformed")); return; }
    const std::string method = first[0];
    const std::string target = first[1];

    std::map<std::string, std::string> headers;
    for (std::size_t i = 1; i < rows.size(); ++i) {
        std::string row = rows[i];
        if (!row.empty() && row.back() == '\r') row.pop_back();
        const auto colon = row.find(':');
        if (colon == std::string::npos) continue;
        std::string value = row.substr(colon + 1);
        while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.erase(value.begin());
        headers[lower(row.substr(0, colon))] = value;
    }

    if (method == "OPTIONS") { respond(fd, Reply{200, "", "text/plain"}); return; }

    std::size_t want = 0;
    if (const auto it = headers.find("content-length"); it != headers.end()) {
        if (it->second.empty() || it->second.size() > 19 ||
            !std::all_of(it->second.begin(), it->second.end(), [](unsigned char c) { return std::isdigit(c); })) {
            respond(fd, fail(400, "Content-Length is not a number"));
            return;
        }
        want = static_cast<std::size_t>(std::stoull(it->second));
    }
    if (want > max_body) { respond(fd, fail(413, "the body is larger than this gateway accepts")); return; }
    while (body.size() < want)
        if (!readMore(fd, body, max_body + 16384, deadline)) { respond(fd, fail(400, "the body ended early")); return; }
    if (body.size() > want) body.resize(want);

    const std::string content_type = headers.count("content-type") ? lower(headers.at("content-type")) : "";
    Reply r;
    try {
        r = route(method, target, content_type, body);
    } catch (const std::exception& e) {
        r = fail(502, std::string("the gateway failed: ") + e.what());
    }
    respond(fd, r);
    std::cout << method << " " << loggedTarget(target) << " -> " << r.code << " (" << r.body.size() << " bytes)\n"
              << std::flush;
}

int serve() {
    const int listener = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listener < 0) { std::cerr << "gateway: cannot make a socket\n"; return 70; }
    int one = 1;
    ::setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(listen_port);
    if (::inet_pton(AF_INET, listen_host.c_str(), &a.sin_addr) != 1) {
        std::cerr << "gateway: --listen wants a numeric address, e.g. 127.0.0.1:8640\n";
        return 64;
    }
    if (::bind(listener, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
        std::cerr << "gateway: cannot bind " << listen_host << ":" << listen_port << ": " << std::strerror(errno) << "\n";
        return 74;
    }
    if (::listen(listener, 64) != 0) { std::cerr << "gateway: cannot listen\n"; return 74; }
    std::cout << "primechain-next-gateway on http://" << listen_host << ":" << listen_port << "/v1/ for " << network
              << " (query " << query_path << ", " << nodes.size() << " node(s))\n"
              << std::flush;

    while (true) {
        const int fd = ::accept(listener, nullptr, nullptr);
        if (fd < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (open_connections.load() >= max_connections) {
            respond(fd, fail(503, "this gateway is busy; try again"));
            ::close(fd);
            continue;
        }
        ++open_connections;
        std::thread([fd] {
            serveOne(fd);
            ::shutdown(fd, SHUT_WR);
            ::close(fd);
            --open_connections;
        }).detach();
    }
    ::close(listener);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    ::signal(SIGPIPE, SIG_IGN);
    for (int i = 1; i < argc; ++i) {
        const std::string s = argv[i];
        if (s.rfind("--", 0) != 0) return usage();
        const std::string name = s.substr(2);
        if (name == "log-addresses") { g[name] = "1"; continue; }
        if (i + 1 >= argc) return usage();
        if (name == "connect") {
            Endpoint e;
            std::string error;
            if (!parseEndpoint(argv[++i], e, error)) { std::cerr << "gateway: --connect: " << error << "\n"; return 64; }
            nodes.push_back(e);
            continue;
        }
        g[name] = argv[++i];
    }
    network = opt("network");
    query_path = opt("query");
    if (network.empty() || query_path.empty()) return usage();
    if (!opt("listen").empty()) {
        Endpoint e;
        std::string error;
        if (!parseEndpoint(opt("listen"), e, error)) { std::cerr << "gateway: --listen: " << error << "\n"; return 64; }
        listen_host = e.host;
        listen_port = e.port;
    }
    if (!opt("timeout").empty()) timeout_s = std::max(1.0, std::stod(opt("timeout")));
    if (!opt("max-connections").empty()) max_connections = std::max(1, std::stoi(opt("max-connections")));
    if (!opt("max-body").empty()) max_body = static_cast<std::size_t>(std::stoull(opt("max-body")));
    log_addresses = flag("log-addresses");
    return serve();
}
