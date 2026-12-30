#include "bba.h"

#ifdef _WIN32
bool lan_link_start(const MacAddress&) { return false; }
void lan_link_send(const uint8_t*, uint32_t) {}
uint32_t lan_link_receive(uint8_t*, uint32_t) { return 0; }
unsigned lan_link_peers() { return 0; }
#else

#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <poll.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "../platform.h"

namespace {
using Clock = std::chrono::steady_clock;
constexpr uint8_t kMagic[4] = {'O', 'T', 'L', '1'};
constexpr uint8_t kHello = 1, kFrame = 2, kReply = 3, kAcknowledge = 4;
constexpr uint16_t kPort = 47653;
constexpr size_t kHeader = 19, kLargest = 1518, kQueue = 256, kWaiting = 128;
constexpr auto kExpiry = std::chrono::seconds(12);
constexpr auto kGiveUp = std::chrono::milliseconds(1500);
constexpr int64_t kShortestRetry = 6000, kLongestRetry = 60000;

struct Waiting {
    uint32_t sequence;
    Clock::time_point first, last;
    unsigned tries;
    std::vector<uint8_t> frame;
};

struct Peer {
    MacAddress mac{};
    sockaddr_in address{};
    Clock::time_point seen;
    uint32_t session = 0;
    uint32_t next = 1, newest = 0;
    uint64_t history = 0;
    int64_t delay = 8000;
    std::deque<Waiting> waiting;
};

int link_socket = -1;
MacAddress own_mac{};
uint32_t own_session = 0;
int wake_pipe[2] = {-1, -1};
uint16_t port = kPort;
std::vector<sockaddr_in> fixed_peers;
std::mutex mutex;
std::vector<Peer> peers;
std::deque<std::vector<uint8_t>> frames;
std::atomic<unsigned> peer_count{0}, dropped{0}, sent{0}, received{0}, repeated{0}, longest{0};

void put32(uint8_t* at, uint32_t value) {
    for (int i = 0; i < 4; ++i) at[i] = uint8_t(value >> (24 - 8 * i));
}
uint32_t get32(const uint8_t* at) { return uint32_t(at[0]) << 24 | uint32_t(at[1]) << 16 | uint32_t(at[2]) << 8 | at[3]; }

void send_packet(uint8_t kind, uint32_t sequence, const uint8_t* data, size_t length, const sockaddr_in& to) {
    uint8_t packet[kHeader + kLargest];
    memcpy(packet, kMagic, 4);
    packet[4] = kind;
    memcpy(packet + 5, own_mac.data(), 6);
    put32(packet + 11, own_session);
    put32(packet + 15, sequence);
    if (length) memcpy(packet + kHeader, data, length);
    sendto(link_socket, packet, kHeader + length, MSG_DONTWAIT, reinterpret_cast<const sockaddr*>(&to), sizeof(to));
}

std::string describe(const sockaddr_in& address) {
    char text[INET_ADDRSTRLEN] = "?";
    inet_ntop(AF_INET, &address.sin_addr, text, sizeof(text));
    return std::string(text) + ":" + std::to_string(ntohs(address.sin_port));
}

void announce() {
    std::vector<sockaddr_in> targets = fixed_peers;
    const auto add = [&](in_addr_t to) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        address.sin_addr.s_addr = to;
        for (const auto& known : targets)
            if (known.sin_addr.s_addr == to && known.sin_port == address.sin_port) return;
        targets.push_back(address);
    };
    ifaddrs* interfaces = nullptr;
    if (getifaddrs(&interfaces) == 0) {
        for (const ifaddrs* at = interfaces; at; at = at->ifa_next) {
            if (!at->ifa_addr || at->ifa_addr->sa_family != AF_INET || !at->ifa_netmask) continue;
            if (!(at->ifa_flags & IFF_UP) || !(at->ifa_flags & IFF_BROADCAST)) continue;
            const in_addr_t own = reinterpret_cast<const sockaddr_in*>(at->ifa_addr)->sin_addr.s_addr;
            const in_addr_t mask = reinterpret_cast<const sockaddr_in*>(at->ifa_netmask)->sin_addr.s_addr;
            add(own | ~mask);
        }
        freeifaddrs(interfaces);
    }
    add(INADDR_BROADCAST);
    {
        std::lock_guard<std::mutex> lock(mutex);
        for (const Peer& peer : peers) targets.push_back(peer.address);
    }
    for (const auto& target : targets) send_packet(kHello, 0, nullptr, 0, target);
}

void expire(Clock::time_point now) {
    std::lock_guard<std::mutex> lock(mutex);
    for (size_t i = 0; i < peers.size();) {
        if (now - peers[i].seen > kExpiry) {
            fprintf(stderr, "[lan] lost %s\n", describe(peers[i].address).c_str());
            peers.erase(peers.begin() + long(i));
        } else {
            ++i;
        }
    }
    peer_count = unsigned(peers.size());
}

bool is_new(Peer& peer, uint32_t sequence) {
    if (sequence > peer.newest) {
        const uint32_t ahead = sequence - peer.newest;
        peer.history = ahead > 63 ? 0 : peer.history << ahead;
        if (peer.newest && ahead <= 64) peer.history |= uint64_t(1) << (ahead - 1);
        peer.newest = sequence;
        return true;
    }
    if (sequence == peer.newest) return false;
    const uint32_t behind = peer.newest - sequence;
    if (behind > 64) return false;
    const uint64_t bit = uint64_t(1) << (behind - 1);
    if (peer.history & bit) return false;
    peer.history |= bit;
    return true;
}

void acknowledge(Peer& peer, uint32_t sequence, Clock::time_point now) {
    for (auto at = peer.waiting.begin(); at != peer.waiting.end(); ++at) {
        if (at->sequence != sequence) continue;
        if (at->tries == 1) {
            const int64_t took = std::chrono::duration_cast<std::chrono::microseconds>(now - at->first).count();
            peer.delay += (took - peer.delay) / 8;
            unsigned known = longest;
            while (unsigned(took) > known && !longest.compare_exchange_weak(known, unsigned(took))) {}
        }
        peer.waiting.erase(at);
        return;
    }
}

Clock::time_point repeat_lost(Clock::time_point now) {
    auto wake = now + std::chrono::milliseconds(100);
    std::lock_guard<std::mutex> lock(mutex);
    for (Peer& peer : peers) {
        for (size_t i = 0; i < peer.waiting.size();) {
            Waiting& packet = peer.waiting[i];
            if (now - packet.first > kGiveUp) {
                ++dropped;
                peer.waiting.erase(peer.waiting.begin() + long(i));
                continue;
            }
            const int64_t base = std::clamp(peer.delay * 2 + 2000, kShortestRetry, kLongestRetry);
            const auto due = packet.last + std::chrono::microseconds(std::min(base * int64_t(packet.tries), kLongestRetry));
            if (due <= now) {
                send_packet(kFrame, packet.sequence, packet.frame.data(), packet.frame.size(), peer.address);
                packet.last = now;
                ++packet.tries;
                ++repeated;
            } else {
                wake = std::min(wake, due);
            }
            ++i;
        }
    }
    return wake;
}

void accept_packet(const uint8_t* packet, size_t length, const sockaddr_in& from) {
    if (length < kHeader || memcmp(packet, kMagic, 4)) return;
    MacAddress mac;
    memcpy(mac.data(), packet + 5, 6);
    if (mac == own_mac) return;
    const uint8_t kind = packet[4];
    const uint32_t session = get32(packet + 11), sequence = get32(packet + 15);
    const auto now = Clock::now();
    bool answer = kind == kHello;
    {
        std::lock_guard<std::mutex> lock(mutex);
        auto peer = std::find_if(peers.begin(), peers.end(), [&](const Peer& known) { return known.mac == mac; });
        if (peer == peers.end()) {
            if (peers.size() >= 15) return;
            Peer fresh;
            fresh.mac = mac;
            fresh.address = from;
            fresh.seen = now;
            fresh.session = session;
            peers.push_back(fresh);
            peer = peers.end() - 1;
            peer_count = unsigned(peers.size());
            fprintf(stderr, "[lan] found %s, %u other device(s)\n", describe(from).c_str(), peer_count.load());
        } else {
            if (peer->session != session) {
                *peer = Peer{};
                peer->mac = mac;
                peer->session = session;
            }
            peer->address = from;
            peer->seen = now;
        }
        if (kind == kAcknowledge) acknowledge(*peer, sequence, now);
        if (kind == kFrame && length > kHeader + 14 && frames.size() < kQueue) {
            send_packet(kAcknowledge, sequence, nullptr, 0, from);
            if (is_new(*peer, sequence)) {
                frames.emplace_back(packet + kHeader, packet + length);
                ++received;
            }
        }
    }
    if (answer) send_packet(kReply, 0, nullptr, 0, from);
}

void worker() {
    plat_thread_name("ohana-lan");
#ifdef __linux__
    setpriority(PRIO_PROCESS, id_t(gettid()), -10);
#endif
    auto next_hello = Clock::now(), next_report = Clock::now() + std::chrono::seconds(4);
    for (;;) {
        const auto now = Clock::now();
        if (now >= next_hello) {
            announce();
            expire(now);
            next_hello = now + std::chrono::milliseconds(peer_count ? 1000 : 400);
        }
        if (now >= next_report) {
            const unsigned out = sent.exchange(0), in = received.exchange(0), lost = dropped.exchange(0);
            const unsigned again = repeated.exchange(0), slowest = longest.exchange(0);
            int64_t delay = 0;
            {
                std::lock_guard<std::mutex> lock(mutex);
                for (const Peer& peer : peers) delay = std::max(delay, peer.delay);
            }
            if (out || in)
                fprintf(stderr, "[lan] devices=%u sent=%u received=%u repeated=%u lost=%u round trip=%.1f ms worst=%.1f ms\n",
                        peer_count.load(), out, in, again, lost, double(delay) / 1000, double(slowest) / 1000);
            next_report = now + std::chrono::seconds(4);
        }
        const auto wake = repeat_lost(now);
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(wake - Clock::now()).count() + 1;
        pollfd wait[2] = {{link_socket, POLLIN, 0}, {wake_pipe[0], POLLIN, 0}};
        if (::poll(wait, 2, int(std::clamp<int64_t>(left, 1, 100))) <= 0) continue;
        if (wait[1].revents) {
            char scrap[64];
            while (read(wake_pipe[0], scrap, sizeof(scrap)) > 0) {}
        }
        for (;;) {
            uint8_t packet[kHeader + kLargest + 1];
            sockaddr_in from{};
            socklen_t size = sizeof(from);
            const ssize_t length = recvfrom(link_socket, packet, sizeof(packet), MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&from), &size);
            if (length <= 0) break;
            if (size_t(length) <= kHeader + kLargest) accept_packet(packet, size_t(length), from);
        }
    }
}

void read_fixed_peers() {
    const char* text = getenv("OHANA_LAN_PEERS");
    std::string list = text ? text : "";
    for (size_t at = 0; at < list.size();) {
        const size_t end = std::min(list.find(',', at), list.size());
        const std::string item = list.substr(at, end - at);
        at = end + 1;
        const size_t colon = item.find(':');
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(colon == std::string::npos ? port : uint16_t(atoi(item.c_str() + colon + 1)));
        if (inet_pton(AF_INET, item.substr(0, colon).c_str(), &address.sin_addr) == 1) fixed_peers.push_back(address);
    }
}
}  // namespace

bool lan_link_start(const MacAddress& mac) {
    own_mac = mac;
    own_session = std::random_device{}();
    if (pipe2(wake_pipe, O_NONBLOCK | O_CLOEXEC) != 0) return false;
    if (const char* text = getenv("OHANA_LAN_PORT")) port = uint16_t(atoi(text));
    read_fixed_peers();
    link_socket = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (link_socket < 0) {
        fprintf(stderr, "[lan] socket: %s\n", strerror(errno));
        return false;
    }
    const int on = 1, priority = IPTOS_LOWDELAY, room = 1 << 19;
    setsockopt(link_socket, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on));
    setsockopt(link_socket, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    setsockopt(link_socket, IPPROTO_IP, IP_TOS, &priority, sizeof(priority));
    setsockopt(link_socket, SOL_SOCKET, SO_RCVBUF, &room, sizeof(room));
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_port = htons(port);
    local.sin_addr.s_addr = INADDR_ANY;
    if (bind(link_socket, reinterpret_cast<const sockaddr*>(&local), sizeof(local)) != 0) {
        fprintf(stderr, "[lan] port %u: %s\n", unsigned(port), strerror(errno));
        close(link_socket);
        link_socket = -1;
        return false;
    }
    fprintf(stderr, "[lan] ready on port %u, address %02x:%02x:%02x:%02x:%02x:%02x\n", unsigned(port), mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    std::thread(worker).detach();
    return true;
}

void lan_link_send(const uint8_t* frame, uint32_t length) {
    if (length < 14 || length > kLargest) return;
    const bool group = frame[0] & 1;
    bool first = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        const auto now = Clock::now();
        for (Peer& peer : peers) {
            if (!group && memcmp(peer.mac.data(), frame, 6)) continue;
            const uint32_t sequence = peer.next++;
            send_packet(kFrame, sequence, frame, length, peer.address);
            first |= peer.waiting.empty();
            if (peer.waiting.size() >= kWaiting) {
                peer.waiting.pop_front();
                ++dropped;
            }
            peer.waiting.push_back({sequence, now, now, 1, std::vector<uint8_t>(frame, frame + length)});
        }
    }
    ++sent;
    if (first && write(wake_pipe[1], "", 1) < 0) {}
}

uint32_t lan_link_receive(uint8_t* frame, uint32_t capacity) {
    std::lock_guard<std::mutex> lock(mutex);
    while (!frames.empty()) {
        const std::vector<uint8_t> next = std::move(frames.front());
        frames.pop_front();
        if (next.size() > capacity) continue;
        memcpy(frame, next.data(), next.size());
        return uint32_t(next.size());
    }
    return 0;
}

unsigned lan_link_peers() { return peer_count; }
#endif
