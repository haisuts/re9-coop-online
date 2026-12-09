// Direct connection: co-op without Steam's lobbies and relay, over plain UDP to an IP address.
// For LAN parties and virtual LANs (Radmin VPN, Hamachi, ZeroTier, Tailscale) or a forwarded port.
//
// The host listens on a UDP port; guests (up to 3) connect to it. Every message goes through the
// host (a guest's message for another guest is passed on), so only the host needs a reachable
// address. Reliable messages are resent until acknowledged and arrive in order, like Steam's.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "net.hpp"

namespace net::direct {

constexpr int kDefaultPort = 27450;

// A host's address packed into a lobby id, so "Copy Lobby ID", "Join by Clipboard ID" and the
// reconnect code treat it like a Steam lobby: 0xD1 in the top byte, IPv4 and port below.
constexpr std::uint64_t kAddrTag = 0xD1ull << 56;
inline bool is_addr_id(std::uint64_t id) { return (id >> 56) == 0xD1; }
std::uint64_t parse_addr(const std::string& text); // "26.1.2.3", "26.1.2.3:27450" or an address id; 0 if none
std::string addr_text(std::uint64_t addr_id);      // "26.1.2.3:27450"

bool active();                                     // hosting, joining or joined
bool engaged();
std::string my_name();                             // the name we joined or host with                                    // active, or failed with an error to show
bool host(int port, std::uint64_t me, const std::string& name);
bool join(std::uint64_t addr_id, std::uint64_t me, const std::string& name);
void leave();
void tick();
void fill(Status& st);
int send(const std::string& data, bool reliable, int channel, std::uint64_t to);
std::vector<Packet> recv(int channel, int max);
std::vector<std::string> local_addresses();        // this PC's IPv4 addresses, VPN ones first

} // namespace net::direct
