#include "bba.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <vector>

#include "../runtime.h"

void exi_raise_adapter_interrupt();

namespace {
constexpr uint32_t kIdentifier = 0x04020200;
constexpr uint32_t kMemory = 0x1000, kFirstPage = 1, kPages = 15, kPage = 256;
constexpr uint32_t kLargestFrame = 1518;

enum Register : uint32_t {
    kControl = 0x00, kSendStatus = 0x04, kReceiveStatus = 0x05, kInterruptMask = 0x08, kInterrupt = 0x09,
    kWritePage = 0x16, kReadPage = 0x18, kAddress = 0x20, kLink = 0x31, kFifo = 0x48, kRegisters = 0x100,
};
enum : uint8_t {
    kReset = 0x01, kTransmit = 0x06, kReceive = 0x08,
    kReceived = 0x02, kSent = 0x04,
    kLinkUp = 0x82, kAdapterEvent = 0x80,
};

struct Adapter {
    uint8_t memory[kMemory] = {};
    uint8_t mask = 0, status = 0;
    uint8_t exi[64] = {};
    uint8_t header[4] = {};
    uint32_t position = 0;
    std::vector<uint8_t> outgoing;
    std::vector<uint8_t> incoming;
    std::deque<std::vector<uint8_t>> local;
    MacAddress mac{};
    uint32_t sent = 0, received = 0;
} adapter;
bool enabled = false;
AdapterExchange exchange;

uint16_t read16(uint32_t at) { return uint16_t(adapter.memory[at] | adapter.memory[at + 1] << 8); }
void write16(uint32_t at, uint16_t value) {
    adapter.memory[at] = uint8_t(value);
    adapter.memory[at + 1] = uint8_t(value >> 8);
}

void update_interrupt() {
    if (adapter.memory[kInterrupt] & adapter.memory[kInterruptMask]) adapter.status |= kAdapterEvent;
    if (adapter.status & adapter.mask) exi_raise_adapter_interrupt();
}

void power_on() {
    memset(adapter.memory, 0, sizeof(adapter.memory));
    memcpy(adapter.memory + kAddress, adapter.mac.data(), adapter.mac.size());
    adapter.memory[kLink] = kLinkUp;
    write16(kWritePage, kFirstPage);
    write16(kReadPage, kFirstPage);
    adapter.outgoing.clear();
}

void transmit_done() {
    adapter.memory[kControl] &= uint8_t(~kTransmit);
    adapter.memory[kSendStatus] = 0;
    adapter.memory[kInterrupt] |= kSent;
    update_interrupt();
}

uint32_t own_address() { return 0x0A4D0000u | uint32_t(adapter.mac[4]) << 8 | (1u + adapter.mac[5] % 253u); }

void append32(std::vector<uint8_t>& to, uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) to.push_back(uint8_t(value >> shift));
}

bool answer_address_request(const std::vector<uint8_t>& frame) {
    constexpr uint32_t kServer = 0x0A4DFFFEu, kMask = 0xFFFF0000u, kLease = 2592000u;
    constexpr size_t kIp = 14, kFixed = 240;
    if (frame.size() < kIp + 28 + kFixed || frame[12] != 0x08 || frame[13] != 0x00 || frame[kIp + 9] != 17) return false;
    const size_t udp = kIp + size_t(frame[kIp] & 15) * 4, request = udp + 8;
    if (frame.size() < request + kFixed || frame[udp + 2] != 0 || frame[udp + 3] != 67) return false;
    uint8_t message = 0;
    for (size_t at = request + kFixed; at + 2 < frame.size() && frame[at] != 255;) {
        if (frame[at] == 0) {
            ++at;
            continue;
        }
        if (frame[at] == 53) message = frame[at + 2];
        at += 2 + frame[at + 1];
    }
    if (message != 1 && message != 3) return true;
    std::vector<uint8_t> reply(kIp + 28);
    reply.insert(reply.end(), frame.begin() + long(request), frame.begin() + long(request + kFixed));
    uint8_t* body = reply.data() + kIp + 28;
    body[0] = 2;
    for (int i = 0; i < 4; ++i) {
        body[16 + i] = uint8_t(own_address() >> (24 - 8 * i));
        body[20 + i] = uint8_t(kServer >> (24 - 8 * i));
    }
    reply.insert(reply.end(), {53, 1, uint8_t(message == 1 ? 2 : 5), 54, 4});
    append32(reply, kServer);
    reply.insert(reply.end(), {51, 4});
    append32(reply, kLease);
    reply.insert(reply.end(), {1, 4});
    append32(reply, kMask);
    reply.insert(reply.end(), {3, 4});
    append32(reply, kServer);
    reply.push_back(255);
    if (reply.size() < kIp + 28 + 300) reply.resize(kIp + 28 + 300);
    const uint32_t total = uint32_t(reply.size() - kIp), payload = total - 20;
    uint8_t* head = reply.data();
    memcpy(head, adapter.mac.data(), 6);
    const uint8_t link[8] = {0x02, 0x09, 0xBF, 0xFF, 0xFF, 0xFE, 0x08, 0x00};
    memcpy(head + 6, link, 8);
    uint8_t* ip = head + kIp;
    const uint8_t start[12] = {0x45, 0, uint8_t(total >> 8), uint8_t(total), 0, 1, 0, 0, 64, 17, 0, 0};
    memcpy(ip, start, 12);
    for (int i = 0; i < 4; ++i) {
        ip[12 + i] = uint8_t(kServer >> (24 - 8 * i));
        ip[16 + i] = 255;
    }
    uint32_t sum = 0;
    for (int i = 0; i < 20; i += 2) sum += uint32_t(ip[i]) << 8 | ip[i + 1];
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    ip[10] = uint8_t(~sum >> 8);
    ip[11] = uint8_t(~sum);
    const uint8_t ports[8] = {0, 67, 0, 68, uint8_t(payload >> 8), uint8_t(payload), 0, 0};
    memcpy(ip + 20, ports, 8);
    adapter.local.push_back(std::move(reply));
    return true;
}

void transmit() {
    const bool kept = exchange.swallow && exchange.swallow(adapter.outgoing.data(), adapter.outgoing.size());
    if (!adapter.outgoing.empty() && !kept && !answer_address_request(adapter.outgoing)) {
        lan_link_send(adapter.outgoing.data(), uint32_t(adapter.outgoing.size()));
        ++adapter.sent;
    }
    adapter.outgoing.clear();
    event_schedule_in(TB_FREQ / 20000, transmit_done);
}

bool store_frame() {
    const uint32_t length = uint32_t(adapter.incoming.size());
    const uint32_t pages = (length + 8 + kPage - 1) / kPage;
    const uint32_t write = read16(kWritePage), read = read16(kReadPage);
    if (write < kFirstPage || write > kPages || read < kFirstPage || read > kPages) return false;
    const uint32_t available = (read + kPages - write - 1) % kPages;
    if (pages > available) return false;
    const uint32_t next = (write - kFirstPage + pages) % kPages + kFirstPage;
    const uint32_t stored = length + 4;
    const uint8_t header[4] = {uint8_t(next), uint8_t((next >> 8 & 15) | (stored & 15) << 4), uint8_t(stored >> 4), 0};
    uint32_t at = write * kPage;
    const auto put = [&](uint8_t value) {
        adapter.memory[at] = value;
        if (++at == kMemory) at = kFirstPage * kPage;
    };
    for (uint8_t value : header) put(value);
    for (uint8_t value : adapter.incoming) put(value);
    for (int i = 0; i < 4; ++i) put(0);
    write16(kWritePage, uint16_t(next));
    adapter.memory[kReceiveStatus] = 0;
    adapter.memory[kInterrupt] |= kReceived;
    ++adapter.received;
    return true;
}

void poll() {
    if (exchange.poll) exchange.poll();
    bool stored = false;
    if (adapter.memory[kControl] & kReceive) {
        for (;;) {
            if (adapter.incoming.empty() && !adapter.local.empty()) {
                adapter.incoming = std::move(adapter.local.front());
                adapter.local.pop_front();
            }
            if (adapter.incoming.empty()) {
                uint8_t frame[kLargestFrame];
                const uint32_t length = lan_link_receive(frame, sizeof(frame));
                if (!length) break;
                if (exchange.refuse && exchange.refuse(frame, length)) continue;
                adapter.incoming.assign(frame, frame + length);
            }
            if (!store_frame()) break;
            adapter.incoming.clear();
            stored = true;
        }
    }
    if (stored) update_interrupt();
    event_schedule_in(TB_FREQ / 2000, poll);
}

void write_register(uint32_t at, uint8_t value) {
    switch (at) {
    case kControl:
        if (value & kReset) {
            power_on();
            return;
        }
        adapter.memory[at] = value;
        if (value & kTransmit) transmit();
        return;
    case kInterrupt:
        adapter.memory[at] &= uint8_t(~value);
        return;
    case kInterruptMask:
        adapter.memory[at] = value;
        update_interrupt();
        return;
    case kLink:
        return;
    case kFifo:
        if (adapter.outgoing.size() < kLargestFrame) adapter.outgoing.push_back(value);
        return;
    default:
        adapter.memory[at] = value;
    }
}

uint8_t memory_transfer(uint32_t offset, uint8_t in, bool writing) {
    const uint32_t start = uint32_t(adapter.header[1]) << 8 | adapter.header[2];
    const uint32_t at = start == kFifo ? start : (start + offset) & (kMemory - 1);
    if (!writing) return adapter.memory[at];
    if (at < kRegisters) write_register(at, in);
    else adapter.memory[at] = in;
    return 0;
}

uint8_t command_transfer(uint32_t offset, uint8_t in, bool writing) {
    const uint8_t command = adapter.header[0] & 0x3F;
    if (writing) {
        if (command == 0x02) {
            adapter.mask = in;
            update_interrupt();
        } else if (command == 0x03) {
            adapter.status &= uint8_t(~in);
        } else if (command + offset < sizeof(adapter.exi)) {
            adapter.exi[command + offset] = in;
        }
        return 0;
    }
    switch (command) {
    case 0x00: return offset < 4 ? uint8_t(kIdentifier >> (24 - 8 * offset)) : 0;
    case 0x01: return 0xF0;
    case 0x02: return adapter.mask;
    case 0x03: return adapter.status;
    case 0x0B: return 1;
    case 0x0F:
        adapter.mask = adapter.status = 0;
        power_on();
        return 0;
    default: return command + offset < sizeof(adapter.exi) ? adapter.exi[command + offset] : 0;
    }
}

bool hex_address(const char* text, MacAddress& mac) {
    unsigned part[6];
    if (!text || sscanf(text, "%x:%x:%x:%x:%x:%x", part, part + 1, part + 2, part + 3, part + 4, part + 5) != 6) return false;
    for (int i = 0; i < 6; ++i) mac[i] = uint8_t(part[i]);
    return true;
}
}  // namespace

bool bba_enabled() { return enabled; }

void bba_set_exchange(const AdapterExchange& chosen) { exchange = chosen; }

void bba_deliver(std::vector<uint8_t> frame) {
    if (adapter.local.size() < 32) adapter.local.push_back(std::move(frame));
}

void bba_own_address(uint8_t* mac) { memcpy(mac, adapter.mac.data(), adapter.mac.size()); }

void bba_init() {
    const char* setting = getenv("OHANA_LAN");
    if (!setting || *setting != '1') return;
    if (!hex_address(getenv("OHANA_LAN_MAC"), adapter.mac)) {
        fprintf(stderr, "[lan] no address for this device\n");
        return;
    }
    if (!lan_link_start(adapter.mac)) return;
    enabled = true;
    power_on();
    event_schedule_in(TB_FREQ / 2000, poll);
}

void bba_select() { adapter.position = 0; }
void bba_deselect() { adapter.position = 0; }

uint8_t bba_transfer(uint8_t in, bool reading) {
    const uint32_t at = adapter.position++;
    const uint32_t command = at == 0 ? 0 : adapter.header[0] & 0x80 ? 4 : 2;
    if (at < 4 && (at == 0 || at < command)) {
        adapter.header[at] = in;
        return 0;
    }
    const bool writing = adapter.header[0] & 0x40;
    if (writing == reading) return 0;
    return command == 4 ? memory_transfer(at - command, in, writing) : command_transfer(at - command, in, writing);
}
