// Offline test of the direct (IP) transport: run build_run.bat. A host and two guests on 127.0.0.1,
// with every datagram dropped at random (RE9COOP_DIRECT_TEST_LOSS percent). Checks: everyone joins and
// sees all players; numbered reliable messages arrive complete and in order, host -> guests,
// guests -> host and guest -> guest (passed on by the host); a 300 KB reliable message arrives intact.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "direct.hpp"

using namespace net;

static std::string big(std::uint64_t seed) {
    std::string s(300000, '\0');
    std::uint64_t x = seed * 0x9E3779B97F4A7C15ull + 1;
    for (auto& c : s) {
        x ^= x << 13; x ^= x >> 7; x ^= x << 17;
        c = static_cast<char>(x);
    }
    return s;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string role = argv[1];
    const bool is_host = role == "host";
    const std::uint64_t me = is_host ? 100 : (role == "g1" ? 201 : 202);
    std::srand(static_cast<unsigned>(me * 7919 + GetTickCount()));
    const int port = 27461;
    bool ok = is_host ? direct::host(port, me, role) : direct::join(direct::parse_addr("127.0.0.1:" + std::to_string(port)), me, role);
    if (!ok) {
        std::printf("%s: start failed\n", role.c_str());
        return 1;
    }
    const auto t0 = GetTickCount64();
    bool sent = false, big_ok = false;
    int next_expect[300] = {}; // per sender slot: next number expected on channel 1
    int got[300] = {}, bad = 0, unrel = 0, members = 0;
    const int N = 300;
    while (GetTickCount64() - t0 < 40000) {
        direct::tick();
        Status st{};
        direct::fill(st);
        members = static_cast<int>(st.members.size());
        if (st.state == State::Error) {
            std::printf("%s: error %s\n", role.c_str(), st.error.c_str());
            return 1;
        }
        if (!sent && st.state == State::InLobby && members == 3 && GetTickCount64() - t0 > 2000) {
            sent = true;
            for (int i = 0; i < N; ++i) {
                std::string m = std::to_string(me) + ":" + std::to_string(i);
                if (role == "g1") direct::send(m, true, 1, 202);      // to the other guest only
                else direct::send(m, true, 1, 0);                     // to everyone
            }
            direct::send(big(me), true, 2, is_host ? 0 : 100);
        }
        if (st.state == State::InLobby && GetTickCount64() % 20 < 6) direct::send("pose", false, 0, 0);
        for (auto& p : direct::recv(0, 256)) unrel += p.data == "pose";
        for (auto& p : direct::recv(1, 256)) {
            const auto colon = p.data.find(':');
            const auto from = std::strtoull(p.data.substr(0, colon).c_str(), nullptr, 10);
            const int n = std::atoi(p.data.c_str() + colon + 1);
            if (from != p.from) ++bad;
            const int slot = static_cast<int>(from % 300);
            if (n != next_expect[slot]) ++bad;
            next_expect[slot] = n + 1;
            ++got[slot];
        }
        for (auto& p : direct::recv(2, 16)) {
            if (p.data == big(p.from)) big_ok = true;
            else ++bad;
        }
        Sleep(2);
    }
    // what each one should have: host <- g2 numbered (g1's go to g2 only), big from both guests
    // g1 <- host numbered, big from host; g2 <- host and g1 numbered, big from host
    bool pass = bad == 0 && big_ok && members == 3 && unrel > 0;
    if (is_host) pass = pass && got[202 % 300] == N && got[201 % 300] == 0;
    if (role == "g1") pass = pass && got[100] == N;
    if (role == "g2") pass = pass && got[100] == N && got[201 % 300] == N;
    std::printf("%s: %s  members=%d bad=%d big=%d unreliable=%d from_host=%d from_g1=%d from_g2=%d\n", role.c_str(),
                pass ? "PASS" : "FAIL", members, bad, big_ok ? 1 : 0, unrel, got[100], got[201 % 300], got[202 % 300]);
    direct::leave();
    return pass ? 0 : 1;
}
