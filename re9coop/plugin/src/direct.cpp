// Direct connection transport (see direct.hpp).
//
// Datagram: ['R']['9'][version][type][src u64][dst u64][body]. dst 0 = everyone.
//   JOIN     guest -> host   body: name
//   WELCOME  host -> guest   body: host name (the guest is in; a roster follows)
//   REFUSE   host -> guest   body: reason
//   ROSTER   host -> guests  body: [count u8] then per player [id u64][ping i16][name len u8][name]
//   PING     either way      body: [t u64]   PONG echoes it back
//   DATA     either way      body: [reliable u8][seq u32][channel u8][index u16][count u16][part]
//   ACK      either way      body: [in order up to u32][count u16][seq u32...]
//   BYE      either way      leaving
// Reliable data has one sequence per link (guest <-> host) and is delivered in order; a message
// bigger than one datagram goes as consecutive reliable pieces, so pieces always arrive in order.
// An unreliable message too big for one datagram is sent reliably.

#include "direct.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>

namespace net::direct {
namespace {

constexpr std::uint8_t kVer = 1;
enum : std::uint8_t { T_JOIN = 1, T_WELCOME = 2, T_REFUSE = 3, T_ROSTER = 4, T_PING = 5, T_PONG = 6, T_DATA = 7, T_ACK = 8, T_BYE = 9 };
constexpr size_t kHdr = 4 + 8 + 8;
constexpr size_t kPiece = 1150;          // fits a VPN's MTU with room to spare
constexpr int kMaxGuests = 3;
constexpr ULONGLONG kTimeout = 15000;    // silence before a link is dropped
constexpr size_t kWindow = 384;          // reliable datagrams in flight per link (~440 KB)
constexpr size_t kMaxQueued = 200000;    // reliable datagrams queued per link before giving up (~230 MB)

struct Out {
    std::string dgram;
    ULONGLONG sent{0};
    int tries{0};
};

struct Link {
    std::uint64_t id{0};
    std::string name;
    sockaddr_in addr{};
    ULONGLONG seen{0}, next_ping{0};
    int ping{-1};
    // sending
    std::uint32_t next_seq{1};
    std::map<std::uint32_t, Out> unacked;
    // receiving
    std::uint32_t expect{1};
    std::map<std::uint32_t, std::string> early; // seq -> body after the reliable header
    std::vector<std::uint32_t> acks;
    std::string assembling;
    std::uint64_t asm_src{0}, asm_dst{0};
};

struct RosterEntry {
    std::uint64_t id;
    std::string name;
    int ping;
};

enum class Mode { Off, Host, Joining, Guest, Failed };

std::recursive_mutex g_mx;
bool g_wsa{false};
SOCKET g_sock{INVALID_SOCKET};
Mode g_mode{Mode::Off};
std::uint64_t g_me{0}, g_host_id{0}, g_lobby{0};
std::string g_name, g_error;
std::vector<std::unique_ptr<Link>> g_links; // host: one per guest; guest: the host
std::vector<RosterEntry> g_roster;          // guest: everyone, from the host
sockaddr_in g_host_addr{};
ULONGLONG g_join_started{0}, g_next_join{0}, g_next_roster{0};
std::deque<Packet> g_in[kMaxChannels];

void put_u16(std::string& s, std::uint16_t v) { s.append(reinterpret_cast<const char*>(&v), 2); }
void put_u32(std::string& s, std::uint32_t v) { s.append(reinterpret_cast<const char*>(&v), 4); }
void put_u64(std::string& s, std::uint64_t v) { s.append(reinterpret_cast<const char*>(&v), 8); }
template <typename T>
T get(const char* p) {
    T v;
    std::memcpy(&v, p, sizeof(T));
    return v;
}

std::string header(std::uint8_t type, std::uint64_t src, std::uint64_t dst) {
    std::string d;
    d.reserve(kHdr + kPiece + 16);
    d.push_back('R');
    d.push_back('9');
    d.push_back(static_cast<char>(kVer));
    d.push_back(static_cast<char>(type));
    put_u64(d, src);
    put_u64(d, dst);
    return d;
}

void raw_send(const sockaddr_in& to, const std::string& d) {
    if (g_sock == INVALID_SOCKET) return;
#ifdef RE9COOP_DIRECT_TEST_LOSS
    if (std::rand() % 100 < RE9COOP_DIRECT_TEST_LOSS) return; // offline test: a lossy network
#endif
    sendto(g_sock, d.data(), static_cast<int>(d.size()), 0, reinterpret_cast<const sockaddr*>(&to), sizeof(to));
}

bool same_addr(const sockaddr_in& a, const sockaddr_in& b) {
    return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port;
}

Link* link_by_addr(const sockaddr_in& a) {
    for (auto& l : g_links) {
        if (same_addr(l->addr, a)) return l.get();
    }
    return nullptr;
}

Link* link_by_id(std::uint64_t id) {
    for (auto& l : g_links) {
        if (l->id == id) return l.get();
    }
    return nullptr;
}

bool wsa() {
    if (g_wsa) return true;
    WSADATA w;
    g_wsa = WSAStartup(MAKEWORD(2, 2), &w) == 0;
    return g_wsa;
}

bool open_socket(int port) {
    if (!wsa()) {
        g_error = "network unavailable (WSAStartup)";
        return false;
    }
    g_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (g_sock == INVALID_SOCKET) {
        g_error = "can't open a UDP socket";
        return false;
    }
    int buf = 8 << 20;
    setsockopt(g_sock, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&buf), sizeof(buf));
    setsockopt(g_sock, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&buf), sizeof(buf));
    // a guest whose host went away gets ICMP "port unreachable": without this, recvfrom fails on it
    // with WSAECONNRESET and the socket stops reading
    BOOL no_reset = FALSE;
    DWORD ret = 0;
    WSAIoctl(g_sock, _WSAIOW(IOC_VENDOR, 12), &no_reset, sizeof(no_reset), nullptr, 0, &ret, nullptr, nullptr);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<u_short>(port));
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(g_sock, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) {
        char e[96];
        std::snprintf(e, sizeof(e), "UDP port %d is busy (another game or program uses it)", port);
        g_error = e;
        closesocket(g_sock);
        g_sock = INVALID_SOCKET;
        return false;
    }
    u_long nb = 1;
    ioctlsocket(g_sock, FIONBIO, &nb);
    return true;
}

void close_all() {
    if (g_sock != INVALID_SOCKET) {
        closesocket(g_sock);
        g_sock = INVALID_SOCKET;
    }
    g_links.clear();
    g_roster.clear();
    for (auto& q : g_in) q.clear();
    g_host_id = g_lobby = 0;
}

void deliver(int channel, std::uint64_t from, std::string data) {
    if (channel < 0 || channel >= kMaxChannels) return;
    auto& q = g_in[channel];
    if (q.size() < 8192) q.push_back({from, std::move(data)});
}

// one reliable datagram to a link (sent now when the window has room, else by tick)
void queue_reliable(Link& l, std::string dgram_without_seq_body, size_t seq_at) {
    const std::uint32_t seq = l.next_seq++;
    std::memcpy(&dgram_without_seq_body[seq_at], &seq, 4);
    auto& o = l.unacked[seq];
    o.dgram = std::move(dgram_without_seq_body);
    if (l.unacked.size() <= kWindow) {
        raw_send(l.addr, o.dgram);
        o.sent = GetTickCount64();
        o.tries = 1;
    }
}

// a whole message to one link: src/dst are the original sender and addressee
void send_on_link(Link& l, std::uint64_t src, std::uint64_t dst, int channel, const std::string& data, bool reliable) {
    if (l.unacked.size() > kMaxQueued) return;
    if (!reliable && data.size() <= kPiece) {
        auto d = header(T_DATA, src, dst);
        d.push_back(0);
        put_u32(d, 0);
        d.push_back(static_cast<char>(channel));
        put_u16(d, 0);
        put_u16(d, 1);
        d += data;
        raw_send(l.addr, d);
        return;
    }
    const size_t count = std::max<size_t>(1, (data.size() + kPiece - 1) / kPiece);
    if (count > 0xFFFF) return;
    for (size_t i = 0; i < count; ++i) {
        auto d = header(T_DATA, src, dst);
        d.push_back(1);
        const size_t seq_at = d.size();
        put_u32(d, 0);
        d.push_back(static_cast<char>(channel));
        put_u16(d, static_cast<std::uint16_t>(i));
        put_u16(d, static_cast<std::uint16_t>(count));
        d.append(data, i * kPiece, kPiece);
        queue_reliable(l, std::move(d), seq_at);
    }
}

// a whole message, delivered to us: the host also passes it on to the guests it is for
void on_message(Link& from_link, std::uint64_t src, std::uint64_t dst, int channel, std::string data, bool reliable) {
    if (g_mode == Mode::Host) {
        for (auto& l : g_links) {
            if (l.get() == &from_link) continue;
            if (dst == 0 || dst == l->id) send_on_link(*l, src, dst, channel, data, reliable);
        }
        if (dst != 0 && dst != g_me) return;
    }
    deliver(channel, src, std::move(data));
}

void on_data(Link& l, std::uint64_t src, std::uint64_t dst, const char* b, size_t n) {
    if (n < 10) return;
    const bool reliable = b[0] != 0;
    const auto seq = get<std::uint32_t>(b + 1);
    const int channel = static_cast<unsigned char>(b[5]);
    if (!reliable) {
        on_message(l, src, dst, channel, std::string(b + 10, n - 10), false);
        return;
    }
    l.acks.push_back(seq);
    if (seq < l.expect || seq - l.expect > 100000) return; // a resend of one we have
    // keep it with its addressing: [src][dst][body]
    std::string body;
    put_u64(body, src);
    put_u64(body, dst);
    body.append(b, n);
    l.early.emplace(seq, std::move(body));
    for (auto it = l.early.find(l.expect); it != l.early.end(); it = l.early.find(l.expect)) {
        const std::string& e = it->second;
        const auto s = get<std::uint64_t>(e.data());
        const auto d = get<std::uint64_t>(e.data() + 8);
        const char* p = e.data() + 16;
        const int ch = static_cast<unsigned char>(p[5]);
        const auto index = get<std::uint16_t>(p + 6);
        const auto count = get<std::uint16_t>(p + 8);
        if (index == 0) {
            l.assembling.clear();
            l.asm_src = s;
            l.asm_dst = d;
        }
        l.assembling.append(p + 10, e.size() - 26);
        if (index + 1 >= count) {
            on_message(l, l.asm_src, l.asm_dst, ch, std::move(l.assembling), true);
            l.assembling.clear();
        }
        l.early.erase(it);
        ++l.expect;
    }
}

void on_ack(Link& l, const char* b, size_t n) {
    if (n < 6) return;
    const auto upto = get<std::uint32_t>(b);
    const auto count = get<std::uint16_t>(b + 4);
    l.unacked.erase(l.unacked.begin(), l.unacked.upper_bound(upto));
    for (size_t i = 0; i < count && 6 + i * 4 + 4 <= n; ++i) l.unacked.erase(get<std::uint32_t>(b + 6 + i * 4));
}

void send_roster() {
    auto d = header(T_ROSTER, g_me, 0);
    d.push_back(static_cast<char>(1 + g_links.size()));
    auto add = [&](std::uint64_t id, int ping, const std::string& name) {
        put_u64(d, id);
        put_u16(d, static_cast<std::uint16_t>(static_cast<std::int16_t>(ping)));
        const auto nl = std::min<size_t>(name.size(), 64);
        d.push_back(static_cast<char>(nl));
        d.append(name, 0, nl);
    };
    add(g_me, 0, g_name);
    for (auto& l : g_links) add(l->id, l->ping, l->name);
    for (auto& l : g_links) raw_send(l->addr, d);
}

void drop_link(Link* l, bool say_bye) {
    if (say_bye) raw_send(l->addr, header(T_BYE, g_me, l->id));
    g_links.erase(std::remove_if(g_links.begin(), g_links.end(), [&](auto& p) { return p.get() == l; }), g_links.end());
    if (g_mode == Mode::Host) send_roster();
}

void fail(const std::string& why) {
    for (auto& l : g_links) raw_send(l->addr, header(T_BYE, g_me, l->id));
    close_all();
    g_mode = Mode::Failed;
    g_error = why;
}

void pump() {
    if (g_sock == INVALID_SOCKET) return;
    static char buf[65536];
    const auto now = GetTickCount64();
    for (int guard = 0; guard < 20000; ++guard) {
        sockaddr_in from{};
        int fl = sizeof(from);
        const int n = recvfrom(g_sock, buf, sizeof(buf), 0, reinterpret_cast<sockaddr*>(&from), &fl);
        if (n < 0) {
            if (WSAGetLastError() == WSAEWOULDBLOCK) break;
            continue; // a stray ICMP error: keep reading
        }
        if (static_cast<size_t>(n) < kHdr || buf[0] != 'R' || buf[1] != '9') continue;
        const auto type = static_cast<std::uint8_t>(buf[3]);
        auto src = get<std::uint64_t>(buf + 4);
        const auto dst = get<std::uint64_t>(buf + 12);
        const char* b = buf + kHdr;
        const size_t bn = n - kHdr;
        if (static_cast<std::uint8_t>(buf[2]) != kVer) {
            if (g_mode == Mode::Host && type == T_JOIN) {
                auto d = header(T_REFUSE, g_me, src);
                d += "the host has a different version of the mod";
                raw_send(from, d);
            }
            continue;
        }
        Link* l = link_by_addr(from);
        if (g_mode == Mode::Host) {
            if (type == T_JOIN) {
                if (l == nullptr) {
                    if (static_cast<int>(g_links.size()) >= kMaxGuests || src == 0 || src == g_me || link_by_id(src)) {
                        auto d = header(T_REFUSE, g_me, src);
                        d += static_cast<int>(g_links.size()) >= kMaxGuests ? "the session is full (4 players)" : "a player with your id is already in";
                        raw_send(from, d);
                        continue;
                    }
                    auto nl = std::make_unique<Link>();
                    nl->id = src;
                    nl->name.assign(b, std::min<size_t>(bn, 64));
                    nl->addr = from;
                    nl->seen = now;
                    l = nl.get();
                    g_links.push_back(std::move(nl));
                }
                auto d = header(T_WELCOME, g_me, src);
                d += g_name;
                raw_send(from, d);
                send_roster();
                continue;
            }
            if (l == nullptr) continue; // not one of ours
            src = l->id;                // a guest speaks only for itself
        } else {
            if (!same_addr(from, g_host_addr)) continue;
            if (type == T_REFUSE) {
                fail("the host refused: " + std::string(b, bn));
                return;
            }
            if (type == T_WELCOME && g_mode == Mode::Joining) {
                auto hl = std::make_unique<Link>();
                hl->id = src;
                hl->name.assign(b, std::min<size_t>(bn, 64));
                hl->addr = from;
                hl->seen = now;
                g_host_id = src;
                g_links.clear();
                g_links.push_back(std::move(hl));
                g_mode = Mode::Guest;
                g_error.clear();
                continue;
            }
            l = g_links.empty() ? nullptr : g_links.front().get();
            if (l == nullptr) continue;
        }
        l->seen = now;
        switch (type) {
        case T_PING: {
            auto d = header(T_PONG, g_me, src);
            d.append(b, std::min<size_t>(bn, 8));
            raw_send(from, d);
            break;
        }
        case T_PONG:
            if (bn >= 8) l->ping = static_cast<int>(std::min<ULONGLONG>(9999, now - get<std::uint64_t>(b)));
            break;
        case T_DATA:
            on_data(*l, src, dst, b, bn);
            break;
        case T_ACK:
            on_ack(*l, b, bn);
            break;
        case T_ROSTER:
            if (g_mode == Mode::Guest && bn >= 1) {
                std::vector<RosterEntry> r;
                size_t p = 1;
                for (int i = 0; i < static_cast<unsigned char>(b[0]) && p + 11 <= bn; ++i) {
                    RosterEntry e;
                    e.id = get<std::uint64_t>(b + p);
                    e.ping = get<std::int16_t>(b + p + 8);
                    const size_t nl = static_cast<unsigned char>(b[p + 10]);
                    p += 11;
                    if (p + nl > bn) break;
                    e.name.assign(b + p, nl);
                    p += nl;
                    r.push_back(std::move(e));
                }
                g_roster = std::move(r);
            }
            break;
        case T_BYE:
            if (g_mode == Mode::Host) {
                drop_link(l, false);
            } else {
                fail("the host closed the session");
                return;
            }
            break;
        default:
            break;
        }
    }
}

void tick_links(ULONGLONG now) {
    for (size_t i = 0; i < g_links.size();) {
        Link& l = *g_links[i];
        if (now - l.seen > kTimeout) {
            if (g_mode == Mode::Guest) {
                fail("lost the connection to the host");
                return;
            }
            drop_link(&l, true);
            continue;
        }
        if (now >= l.next_ping) {
            l.next_ping = now + 500;
            auto d = header(T_PING, g_me, l.id);
            put_u64(d, now);
            raw_send(l.addr, d);
        }
        // acknowledgements: everything in order so far, plus what came early
        if (!l.acks.empty()) {
            auto d = header(T_ACK, g_me, l.id);
            put_u32(d, l.expect - 1);
            std::vector<std::uint32_t> extra;
            for (const auto& e : l.early) {
                if (extra.size() >= 200) break;
                extra.push_back(e.first);
            }
            put_u16(d, static_cast<std::uint16_t>(extra.size()));
            for (auto s : extra) put_u32(d, s);
            raw_send(l.addr, d);
            l.acks.clear();
        }
        // resends, and new ones as the window frees up
        const ULONGLONG rto = 150 + static_cast<ULONGLONG>(std::max(0, l.ping)) * 2;
        size_t k = 0;
        int burst = 0;
        for (auto it = l.unacked.begin(); it != l.unacked.end() && k < kWindow && burst < 128; ++it, ++k) {
            Out& o = it->second;
            if (o.tries == 0 || now - o.sent >= rto * std::min(o.tries, 4)) {
                raw_send(l.addr, o.dgram);
                o.sent = now;
                ++o.tries;
                ++burst;
            }
        }
        ++i;
    }
    if (g_mode == Mode::Host && now >= g_next_roster) {
        g_next_roster = now + 1000;
        send_roster();
    }
}

std::uint64_t pack_addr(std::uint32_t ip_host_order, int port) {
    return kAddrTag | (static_cast<std::uint64_t>(ip_host_order) << 16) | static_cast<std::uint16_t>(port);
}

int rank(std::uint32_t ip) {
    const int a = ip >> 24, b = (ip >> 16) & 0xFF;
    if (a == 26) return 0;                      // Radmin VPN
    if (a == 25) return 1;                      // Hamachi
    if (a == 100 && b >= 64 && b < 128) return 2; // Tailscale
    if (a == 192 && b == 168) return 3;
    if (a == 10) return 4;
    if (a == 172 && b >= 16 && b < 32) return 5;
    if (a == 169 && b == 254) return 9;          // no DHCP answer
    return 6;
}

std::vector<std::uint32_t> local_ips() {
    std::vector<std::uint32_t> out;
    if (!wsa()) return out;
    char host[256];
    if (gethostname(host, sizeof(host)) != 0) return out;
    addrinfo hints{};
    hints.ai_family = AF_INET;
    addrinfo* res = nullptr;
    if (getaddrinfo(host, nullptr, &hints, &res) != 0) return out;
    for (auto* p = res; p; p = p->ai_next) {
        const auto ip = ntohl(reinterpret_cast<sockaddr_in*>(p->ai_addr)->sin_addr.s_addr);
        if ((ip >> 24) == 127 || std::find(out.begin(), out.end(), ip) != out.end()) continue;
        out.push_back(ip);
    }
    freeaddrinfo(res);
    std::stable_sort(out.begin(), out.end(), [](auto x, auto y) { return rank(x) < rank(y); });
    return out;
}

std::string ip_text(std::uint32_t ip) {
    char b[24];
    std::snprintf(b, sizeof(b), "%u.%u.%u.%u", ip >> 24, (ip >> 16) & 0xFF, (ip >> 8) & 0xFF, ip & 0xFF);
    return b;
}

} // namespace

std::uint64_t parse_addr(const std::string& text) {
    unsigned a, b, c, d, port = kDefaultPort;
    char tail = 0;
    const char* s = text.c_str();
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') ++s;
    int n = sscanf_s(s, "%u.%u.%u.%u:%u%c", &a, &b, &c, &d, &port, &tail, 1u);
    if (n < 4) {
        // a packed address id as digits
        char* end = nullptr;
        const auto v = std::strtoull(s, &end, 10);
        return is_addr_id(v) ? v : 0;
    }
    if (n == 4) port = kDefaultPort;
    if (a > 255 || b > 255 || c > 255 || d > 255 || port == 0 || port > 65535) return 0;
    return pack_addr((a << 24) | (b << 16) | (c << 8) | d, static_cast<int>(port));
}

std::string addr_text(std::uint64_t id) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), ":%u", static_cast<unsigned>(id & 0xFFFF));
    return ip_text(static_cast<std::uint32_t>((id >> 16) & 0xFFFFFFFF)) + buf;
}

std::vector<std::string> local_addresses() {
    std::lock_guard _{g_mx};
    std::vector<std::string> out;
    for (auto ip : local_ips()) out.push_back(ip_text(ip));
    return out;
}

bool active() {
    std::lock_guard _{g_mx};
    return g_mode == Mode::Host || g_mode == Mode::Joining || g_mode == Mode::Guest;
}

std::string my_name() {
    std::lock_guard _{g_mx};
    return g_name;
}

bool engaged() {
    std::lock_guard _{g_mx};
    return g_mode != Mode::Off;
}

bool host(int port, std::uint64_t me, const std::string& name) {
    std::lock_guard _{g_mx};
    leave();
    if (port <= 0 || port > 65535) port = kDefaultPort;
    g_me = me;
    g_name = name;
    g_error.clear();
    if (!open_socket(port)) {
        g_mode = Mode::Failed;
        return false;
    }
    const auto ips = local_ips();
    g_lobby = pack_addr(ips.empty() ? 0x7F000001u : ips.front(), port);
    g_host_id = me;
    g_mode = Mode::Host;
    return true;
}

bool join(std::uint64_t addr_id, std::uint64_t me, const std::string& name) {
    std::lock_guard _{g_mx};
    leave();
    if (!is_addr_id(addr_id)) return false;
    g_me = me;
    g_name = name;
    g_error.clear();
    if (!open_socket(0)) {
        g_mode = Mode::Failed;
        return false;
    }
    g_host_addr = {};
    g_host_addr.sin_family = AF_INET;
    g_host_addr.sin_port = htons(static_cast<u_short>(addr_id & 0xFFFF));
    g_host_addr.sin_addr.s_addr = htonl(static_cast<std::uint32_t>((addr_id >> 16) & 0xFFFFFFFF));
    g_lobby = addr_id;
    g_mode = Mode::Joining;
    g_join_started = GetTickCount64();
    g_next_join = 0;
    return true;
}

void leave() {
    std::lock_guard _{g_mx};
    if (g_mode == Mode::Off) return;
    if (g_mode == Mode::Joining) raw_send(g_host_addr, header(T_BYE, g_me, 0));
    for (auto& l : g_links) raw_send(l->addr, header(T_BYE, g_me, l->id));
    close_all();
    g_mode = Mode::Off;
    g_error.clear();
}

void tick() {
    std::lock_guard _{g_mx};
    if (g_mode == Mode::Off || g_mode == Mode::Failed) return;
    pump();
    if (g_mode == Mode::Off || g_mode == Mode::Failed) return;
    const auto now = GetTickCount64();
    if (g_mode == Mode::Joining) {
        if (now - g_join_started > 12000) {
            fail("no answer from " + addr_text(g_lobby) +
                 " (is the host's session started? same VPN network? firewall allows the game?)");
            return;
        }
        if (now >= g_next_join) {
            g_next_join = now + 400;
            auto d = header(T_JOIN, g_me, 0);
            d += g_name;
            raw_send(g_host_addr, d);
        }
        return;
    }
    tick_links(now);
}

void fill(Status& st) {
    std::lock_guard _{g_mx};
    st.error = g_error;
    st.members.clear();
    st.is_host = g_mode == Mode::Host;
    st.me = g_me;
    switch (g_mode) {
    case Mode::Off:
        st.state = State::Idle;
        st.lobby = st.owner = 0;
        return;
    case Mode::Failed:
        st.state = State::Error;
        st.lobby = st.owner = 0;
        return;
    case Mode::Joining:
        st.state = State::Joining;
        st.lobby = g_lobby;
        st.direct_addr = addr_text(g_lobby);
        st.owner = 0;
        return;
    default:
        break;
    }
    st.state = State::InLobby;
    st.lobby = g_lobby;
    st.direct_addr = addr_text(g_lobby);
    st.owner = g_host_id;
    auto member = [](std::uint64_t id, const std::string& name, int ping, bool relayed, int pending) {
        Member m{};
        m.id = id;
        m.name = name;
        m.conn_state = 3;
        m.ping = ping;
        m.relayed = relayed;
        m.pending_rel = pending;
        m.conn_debug = "direct";
        return m;
    };
    if (g_mode == Mode::Host) {
        st.members.push_back(member(g_me, g_name, 0, false, 0));
        for (auto& l : g_links) st.members.push_back(member(l->id, l->name, l->ping, false, static_cast<int>(l->unacked.size())));
    } else {
        const Link* hl = g_links.empty() ? nullptr : g_links.front().get();
        bool have_me = false;
        for (auto& e : g_roster) {
            if (e.id == g_me) have_me = true;
            const bool is_host = e.id == g_host_id;
            const int ping = is_host && hl ? hl->ping : (e.id == g_me ? 0 : (hl ? std::max(0, hl->ping) + std::max(0, e.ping) : -1));
            st.members.push_back(member(e.id, e.name, ping, !is_host && e.id != g_me,
                                        is_host && hl ? static_cast<int>(hl->unacked.size()) : 0));
        }
        if (!have_me) st.members.push_back(member(g_me, g_name, 0, false, 0));
        if (g_roster.empty() && hl) st.members.push_back(member(hl->id, hl->name, hl->ping, false, 0));
    }
}

int send(const std::string& data, bool reliable, int channel, std::uint64_t to) {
    std::lock_guard _{g_mx};
    if (channel < 0 || channel >= kMaxChannels) return 0;
    if (g_mode == Mode::Host) {
        int count = 0;
        for (auto& l : g_links) {
            if (to == 0 || to == l->id) {
                send_on_link(*l, g_me, to, channel, data, reliable);
                ++count;
            }
        }
        return count;
    }
    if (g_mode == Mode::Guest && !g_links.empty()) {
        if (to == g_me) return 0;
        send_on_link(*g_links.front(), g_me, to, channel, data, reliable);
        if (to != 0) return 1;
        return std::max<int>(1, static_cast<int>(g_roster.size()) - 1);
    }
    return 0;
}

std::vector<Packet> recv(int channel, int max) {
    std::lock_guard _{g_mx};
    std::vector<Packet> out;
    if (channel < 0 || channel >= kMaxChannels) return out;
    pump();
    auto& q = g_in[channel];
    while (!q.empty() && static_cast<int>(out.size()) < max) {
        out.push_back(std::move(q.front()));
        q.pop_front();
    }
    return out;
}

} // namespace net::direct
