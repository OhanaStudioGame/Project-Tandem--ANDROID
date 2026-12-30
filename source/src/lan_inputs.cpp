#include "lan_inputs.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "gx/render.h"
#include "hw/bba.h"
#include "runtime.h"

namespace mkdd {
namespace {
constexpr uint32_t kManagerPointer = 0x803D5C58;
constexpr uint32_t kState = 0x96C, kFrame = 0x970, kStarted = 0x972, kSleeping = 0x973, kWaiting = 0x975;
constexpr uint32_t kOwnSlot = 0xC58, kRing = 0xCFC, kOwnInputs = 0xD1C, kConsoles = 0x12E8, kLinkId = 0x12E9, kPrevious = 0x14;
constexpr uint32_t kReady = 0xC, kPlaying = 0xD, kRestarting = 0x11;
constexpr uint32_t kPlayInfo = 0x803D0A60, kScreensChoice = 7;
constexpr uint16_t kGamePort = 0x6790;
constexpr uint8_t kInputPacket = 3, kSleepPacket = 4, kRestartPacket = 5;
constexpr int kMost = 8, kStored = 64, kSent = 6, kConsoleEntries = 3;
constexpr size_t kPrefix = 8, kEntry = 20;
constexpr uint64_t kRepeat = TB_FREQ / 100, kInsist = TB_FREQ / 200;

struct Inputs {
    bool valid = false, sleeping = false;
    uint16_t epoch = 0;
    uint32_t index = 0, checksum = 0;
    std::array<uint8_t, 8> data{};
};

std::array<std::array<Inputs, kStored>, kMost> stored;
uint32_t manager = 0, session = 0;
uint16_t epoch = 0;
uint32_t latest = 0, next = 0, address[kMost] = {};
int consoles = 0, slot = 0;
bool active = false, started = false;
std::string names[kMost];
uint64_t missing[kMost] = {};
uint64_t last_poll = 0;
uint64_t last_cast = 0, last_delivery = 0, next_report = 0;
unsigned casts = 0, repeats = 0, deliveries = 0, insisted = 0, stalls = 0, late_packets = 0, recovered = 0;
bool stalled = false, desync = false;

bool in_ram(uint32_t at) { return at >= 0x80000000 && at < 0x81800000 - 0x1400 && !(at & 3); }

void put16(uint8_t* at, uint16_t value) {
    at[0] = uint8_t(value >> 8);
    at[1] = uint8_t(value);
}
void put32(uint8_t* at, uint32_t value) {
    put16(at, uint16_t(value >> 16));
    put16(at + 2, uint16_t(value));
}
uint16_t get16(const uint8_t* at) { return uint16_t(at[0] << 8 | at[1]); }
uint32_t get32(const uint8_t* at) { return uint32_t(get16(at)) << 16 | get16(at + 2); }

const Inputs* find(int from, uint16_t when, uint32_t index) {
    const Inputs& inputs = stored[size_t(from)][index % kStored];
    return inputs.valid && inputs.epoch == when && inputs.index == index ? &inputs : nullptr;
}

void keep(int from, const Inputs& inputs) {
    Inputs& place = stored[size_t(from)][inputs.index % kStored];
    if (place.valid && place.epoch == inputs.epoch && place.index == inputs.index) return;
    if (place.valid && (place.epoch > inputs.epoch || (place.epoch == inputs.epoch && place.index > inputs.index))) return;
    place = inputs;
}

void cast() {
    uint8_t message[kPrefix + kSent * kEntry] = {};
    int count = 0;
    for (uint32_t back = 0; back < kSent && back <= latest; ++back) {
        const Inputs* inputs = find(slot, epoch, latest - back);
        if (!inputs) break;
        uint8_t* at = message + kPrefix + size_t(count++) * kEntry;
        put16(at, inputs->epoch);
        at[2] = inputs->sleeping;
        put32(at + 4, inputs->index);
        put32(at + 8, inputs->checksum);
        memcpy(at + 12, inputs->data.data(), 8);
    }
    put32(message, session);
    message[4] = uint8_t(slot);
    message[5] = uint8_t(consoles);
    message[6] = uint8_t(count);
    lan_link_cast(message, uint32_t(kPrefix + size_t(count) * kEntry));
    last_cast = now_ticks();
    ++casts;
}

void take_messages() {
    uint8_t message[kPrefix + kSent * kEntry];
    std::string sender;
    while (const uint32_t length = lan_link_take(message, sizeof(message), sender)) {
        if (length < kPrefix || !active || get32(message) != session) continue;
        const int from = message[4], count = message[6];
        if (from >= consoles || from == slot || message[5] != consoles || count > kSent) continue;
        if (length < kPrefix + size_t(count) * kEntry) continue;
        if (!sender.empty()) names[from] = sender;
        for (int i = 0; i < count; ++i) {
            const uint8_t* at = message + kPrefix + size_t(i) * kEntry;
            Inputs inputs;
            inputs.valid = true;
            inputs.epoch = get16(at);
            inputs.sleeping = at[2] != 0;
            inputs.index = get32(at + 4);
            inputs.checksum = get32(at + 8);
            memcpy(inputs.data.data(), at + 12, 8);
            keep(from, inputs);
        }
    }
}

void capture(const Inputs& inputs) {
    keep(slot, inputs);
    latest = inputs.index;
    cast();
}

void begin_epoch() {
    ++epoch;
    next = 0;
    started = false;
    Inputs first;
    first.valid = true;
    first.epoch = epoch;
    capture(first);
}

void read_own() {
    const uint8_t frame = mem_r8(manager + kFrame);
    const bool fresh = frame == 0 && mem_r8(manager + kStarted) == 0;
    if (fresh) {
        if (epoch == 0 || started) begin_epoch();
        return;
    }
    const uint32_t own = mem_r32(manager + kOwnInputs);
    if (!in_ram(own) || mem_r8(own) != 1) return;
    const uint8_t number = mem_r8(own + 1);
    if (number == 0 && !started) return;
    if (number == 1 && uint8_t(latest) != 0 && uint8_t(latest) != 1) begin_epoch();
    if (epoch == 0) begin_epoch();
    const uint8_t behind = uint8_t(number - uint8_t(latest));
    if (behind == 0 || behind > kConsoleEntries) return;
    started = true;
    if (behind > 1) ++recovered;
    for (uint8_t back = uint8_t(behind - 1);; --back) {
        uint32_t entry = own;
        for (uint8_t i = 0; i < back && in_ram(entry); ++i) entry = mem_r32(entry + kPrevious);
        if (!in_ram(entry) || mem_r8(entry) != 1 || mem_r8(entry + 1) != uint8_t(number - back)) entry = own;
        Inputs inputs;
        inputs.valid = true;
        inputs.epoch = epoch;
        inputs.index = latest + 1;
        inputs.sleeping = mem_r8(manager + kSleeping) != 0;
        inputs.checksum = entry == own && back ? 0 : mem_r32(entry + 4);
        for (uint32_t i = 0; i < 8; ++i) inputs.data[i] = mem_r8(entry + 8 + i);
        keep(slot, inputs);
        latest = inputs.index;
        if (!back) break;
    }
    cast();
}

void clear_first_entry() {
    uint32_t entry = mem_r32(manager + kOwnInputs);
    for (int i = 0; i < kConsoleEntries && in_ram(entry); ++i, entry = mem_r32(entry + kPrevious)) {
        if (mem_r8(entry + 1) != 0) continue;
        mem_w32(entry + 8, 0);
        mem_w32(entry + 12, 0);
    }
}

bool deliver(uint32_t index) {
    const Inputs* now[kMost];
    for (int i = 0; i < consoles; ++i)
        if (!(now[i] = find(i, epoch, index))) return false;
    if (index == 0) clear_first_entry();
    const size_t length = 8 + size_t(consoles) * 16, ip = 14, udp = ip + 20, body = udp + 8;
    std::vector<uint8_t> frame(std::max<size_t>(body + length, 60));
    const uint8_t link[8] = {0x02, 0x09, 0xBF, 0xFF, 0xFF, 0xFD, 0x08, 0x00};
    bba_own_address(frame.data());
    memcpy(frame.data() + 6, link, 8);
    uint8_t* head = frame.data() + ip;
    head[0] = 0x45;
    put16(head + 2, uint16_t(28 + length));
    head[8] = 64;
    head[9] = 17;
    put32(head + 12, address[(slot + consoles - 1) % consoles]);
    put32(head + 16, address[slot]);
    uint32_t sum = 0;
    for (int i = 0; i < 20; i += 2) sum += get16(head + i);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    put16(head + 10, uint16_t(~sum));
    put16(frame.data() + udp, kGamePort);
    put16(frame.data() + udp + 2, kGamePort);
    put16(frame.data() + udp + 4, uint16_t(8 + length));
    uint8_t* packet = frame.data() + body;
    packet[0] = kInputPacket;
    packet[1] = uint8_t(consoles << 4);
    packet[3] = uint8_t(index);
    put32(packet + 4, now[0]->checksum);
    for (int i = 0; i < consoles; ++i) {
        if (now[i]->sleeping) packet[2] |= uint8_t(1 << i);
        memcpy(packet + 8 + i * 16, now[i]->data.data(), 8);
        const Inputs* before = index ? find(i, epoch, index - 1) : nullptr;
        if (before) memcpy(packet + 16 + i * 16, before->data.data(), 8);
        if (now[i]->checksum && now[0]->checksum && now[i]->checksum != now[0]->checksum && !desync) {
            desync = true;
            fprintf(stderr, "[lan] phones disagree at %u/%u: %08x %08x\n", epoch, index, now[0]->checksum, now[i]->checksum);
        }
    }
    bba_deliver(std::move(frame));
    last_delivery = now_ticks();
    return true;
}

void stop() {
    if (active) gx::set_frame_skip(false);
    active = false;
}

bool find_consoles() {
    const int count = mem_r8(manager + kConsoles), own = mem_r8(manager + kOwnSlot);
    if (count < 2 || count > kMost || own >= count) return false;
    uint32_t tag = 2166136261u ^ mem_r8(manager + kLinkId);
    for (int i = 0; i < count; ++i) {
        const uint32_t info = mem_r32(manager + kRing + uint32_t(i) * 4);
        if (!in_ram(info)) return false;
        address[i] = mem_r32(info + 4);
        tag = (tag ^ address[i]) * 16777619u;
    }
    if (active && tag == session) return true;
    for (auto& each : stored) each.fill(Inputs{});
    consoles = count;
    slot = own;
    session = tag;
    epoch = 0;
    latest = next = 0;
    started = desync = false;
    active = true;
    gx::set_frame_skip(true);
    for (auto& name : names) name.clear();
    fprintf(stderr, "[lan] direct inputs: %d phones, this one is %d, game %08x\n", consoles, slot, session);
    return true;
}

void report(uint64_t now) {
    if (now < next_report) return;
    if (casts) fprintf(stderr, "[lan] inputs: sent=%u again=%u used=%u insisted=%u stalls=%u late=%u recovered=%u\n", casts, repeats, deliveries, insisted, stalls, late_packets, recovered);
    std::string waits;
    for (int i = 0; i < consoles; ++i) {
        char text[64];
        snprintf(text, sizeof(text), " %d/%s=%u", i, i == slot ? "me" : names[i].empty() ? "?" : names[i].c_str(),
                 unsigned(missing[i] * 1000 / TB_FREQ));
        waits += text;
        missing[i] = 0;
    }
    if (casts) fprintf(stderr, "[lan] waited for (ms):%s | frames not drawn here: %u\n", waits.c_str(), gx::take_skipped_frames());
    casts = repeats = deliveries = insisted = stalls = late_packets = recovered = 0;
    next_report = now + TB_FREQ * 4;
}

void poll() {
    manager = mem_r32(kManagerPointer);
    if (!in_ram(manager)) {
        stop();
        return;
    }
    if (mem_r8(kPlayInfo + kScreensChoice)) mem_w8(kPlayInfo + kScreensChoice, 0);
    const uint32_t state = mem_r32(manager + kState);
    if (state < kReady || state > kRestarting + 1) {
        stop();
        take_messages();
        return;
    }
    if (state != kReady && state != kPlaying && state != kRestarting) {
        take_messages();
        return;
    }
    if (!find_consoles()) return;
    read_own();
    take_messages();
    while (deliver(next)) {
        ++next;
        ++deliveries;
    }
    const uint64_t now = now_ticks();
    const bool waiting = state == kRestarting || mem_r8(manager + kWaiting) != 0;
    if (waiting && !stalled) ++stalls;
    stalled = waiting;
    if (waiting && state == kPlaying && last_poll)
        for (int i = 0; i < consoles; ++i)
            if (!find(i, epoch, next)) missing[i] += now - last_poll;
    last_poll = now;
    if (waiting && next && now - last_delivery > kInsist) {
        const uint32_t needed = state == kRestarting ? 0 : latest ? latest - 1 : 0;
        for (uint32_t index = needed; index < next; ++index) deliver(index);
        ++insisted;
    }
    static uint64_t waiting_since = 0;
    static bool explained = false;
    if (!waiting || state != kPlaying) {
        waiting_since = now;
        explained = false;
    } else if (!explained && now - waiting_since > TB_FREQ * 3 / 2) {
        explained = true;
        const uint32_t own = mem_r32(manager + kOwnInputs);
        fprintf(stderr, "[lan] stuck: state=%u frame=%u epoch=%u own=%u next=%u entry=%u/%u\n", state, mem_r8(manager + kFrame), epoch,
                latest, next, in_ram(own) ? mem_r8(own) : 99, in_ram(own) ? mem_r8(own + 1) : 0);
        for (int i = 0; i < consoles; ++i) {
            uint32_t newest = 0, when = 0;
            for (const Inputs& each : stored[size_t(i)])
                if (each.valid && (each.epoch > when || (each.epoch == when && each.index > newest))) {
                    when = each.epoch;
                    newest = each.index;
                }
            fprintf(stderr, "[lan] stuck: phone %d has %u/%u\n", i, when, newest);
        }
    }
    if (now - last_cast > kRepeat) {
        cast();
        ++repeats;
    }
    report(now);
}

int game_packet(const uint8_t* frame, size_t length) {
    if (!active || length < 43 || frame[12] != 0x08 || frame[13] != 0x00 || frame[23] != 17) return 0;
    const size_t udp = 14 + size_t(frame[14] & 15) * 4;
    return length > udp + 8 && get16(frame + udp + 2) == kGamePort ? frame[udp + 8] : 0;
}

bool swallow(const uint8_t* frame, size_t length) { return game_packet(frame, length) == kInputPacket; }

bool refuse(const uint8_t* frame, size_t length) {
    const int kind = game_packet(frame, length);
    if (kind != kSleepPacket && kind != kRestartPacket) return false;
    const uint32_t state = mem_r32(manager + kState);
    const bool late = kind == kRestartPacket ? state == kReady || state == kPlaying
                                             : state == kPlaying && mem_r8(manager + kSleeping) == 0;
    late_packets += late;
    return late;
}
}  // namespace

void lan_inputs_install() {
    static const bool installed = [] {
        if (bba_enabled()) bba_set_exchange({poll, swallow, refuse});
        return true;
    }();
    (void)installed;
}
}  // namespace mkdd
