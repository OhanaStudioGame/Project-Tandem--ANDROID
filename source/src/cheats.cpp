#include "cheats.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "race.h"
#include "recomp.h"
#include "runtime.h"

namespace mkdd {
namespace {
constexpr uint32_t kRaceManager = 0x803D5628, kKartCtrl = 0x803D63C8, kItemManager = 0x803D5D80;
constexpr uint32_t kButtonDelay = 0x803D5DA0;
constexpr uint32_t kInfo = 0x38, kKartCount = 0x1C, kPads = 0x34, kKartInfoSize = 0x18;
constexpr uint32_t kBodies = 0xA0, kDriver = 0x5B2;
constexpr uint32_t kStock = 0x24C, kEquipped = 0x2CC, kHearts = 0x33C, kRoulettes = 0x35C, kFree = 0x4F0;
constexpr uint32_t kItemKind = 0x7C, kNoItem = 16, kKinds = 22;
constexpr int kKarts = 8, kRefillDelay = 45, kRunningRace = 2;
constexpr uint32_t kRaceItems = 0x2EFFFF;
constexpr uint32_t kBattleItems = 0x2E817F;
constexpr uint32_t kLightning = 1u << 10;
constexpr uint32_t kItemState = 0x118, kInHand = 1;
constexpr uint32_t kDiscard = 0x802146E0, kDiscardGroup = 0x802151FC;
constexpr uint32_t kSmallData = 0x803DB240, kSmallConstants = 0x803DE3E0;
constexpr int kOrder[] = {5, 18, 12, 6, 0, 17, 1, 2, 19, 13, 3, 4, 15, 8, 7, 21, 11, 14, 10};
constexpr uint32_t kSpeeds[] = {0x3F0, 0x3F4, 0x3F8, 0x3FC, 0x51C, 0x520, 0x524};

struct Slot {
    uint32_t last = kNoItem;
    int wait = 0;
    bool swap = false;
    uint32_t discarded = 0;
};
struct Speed {
    uint32_t body = 0;
    uint32_t written[std::size(kSpeeds)] = {};
};
Slot slots[kKarts][2];
Speed speeds[kKarts];
std::atomic<unsigned> presses{0}, notices{0};

bool in_ram(uint32_t a, uint32_t size) { return a >= 0x80000000u && a + size <= 0x80000000u + RAM_SIZE && !(a & 3); }

uint32_t allowed(int mode) {
    switch (mode) {
    case kGrandPrix: case kVersus: return kRaceItems;
    case kBalloonBattle: return kBattleItems;
    case kEscapeBattle: return kBattleItems | kLightning;
    default: return 0;
    }
}

uint32_t single(uint32_t kind) {
    switch (kind) {
    case 17: return 0;
    case 18: return 5;
    case 19: return 2;
    case 21: return 9;
    default: return kind;
    }
}
uint32_t pieces(uint32_t kind) { return kind == 21 ? 5 : kind > 16 ? 3 : 1; }
uint32_t reserve(uint32_t kind) { return kind == 3 ? 5 : kind == 5 ? 10 : 0; }

uint32_t stock_of(uint32_t manager, int kart, int driver) { return manager + kStock + kart * 16 + driver * 8; }

bool available(uint32_t manager, int karts, int kart, uint32_t kind, uint32_t kinds) {
    if (kind >= kKinds || !(kinds >> kind & 1)) return false;
    if (kind == 14 && mem_r32(manager + kHearts + kart * 4)) return false;
    const uint32_t base = single(kind);
    uint32_t needed = pieces(kind) + reserve(base), sets = 1;
    for (int i = 0; i < karts; i++)
        for (int j = 0; j < 2; j++) {
            const uint32_t waiting = mem_r32(stock_of(manager, i, j));
            if (waiting < kKinds && waiting != kNoItem && single(waiting) == base) needed += pieces(waiting);
            if (waiting == kind) sets++;
        }
    if (mem_r32(manager + kFree + base * 12 + 8) < needed) return false;
    return kind < 17 || mem_r32(manager + kFree + kind * 12 + 8) >= sets;
}

void discard(uint32_t object) {
    CPU* c = cpu_current();
    if (!c) return;
    const CPU saved = *c;
    c->msr &= ~MSR_EE;
    c->r[1] = (c->r[1] - 0x100) & ~15u;
    c->r[2] = kSmallConstants;
    c->r[13] = kSmallData;
    c->r[3] = object;
    call_indirect(c, mem_r32(object + kItemKind) > 16 ? kDiscardGroup : kDiscard);
    *c = saved;
}

void next_item(CheatOptions& options, uint32_t manager, int kart, int thrower, uint32_t kinds) {
    Slot& slot = slots[kart][thrower];
    const uint32_t held = mem_r32(manager + kEquipped + kart * 8 + thrower * 4);
    const bool holding = in_ram(held, 0x120);
    const int now = options.item >= 0 ? options.item : int(holding ? mem_r32(held + kItemKind) : slot.last);
    const size_t count = std::size(kOrder);
    size_t at = std::find(std::begin(kOrder), std::end(kOrder), now) - std::begin(kOrder);
    if (at == count) at = count - 1;
    for (size_t i = 0; i < count; i++) {
        at = (at + 1) % count;
        if (kinds >> kOrder[at] & 1) break;
    }
    options.item = kOrder[at];
    notices.store(((notices.load() >> 8) + 1) << 8 | unsigned(options.item));
    if (slot.discarded == held && held) return;
    if (holding && mem_r32(held + kItemState) == kInHand) {
        slot.discarded = held;
        slot.swap = true;
        discard(held);
    } else if (options.endless && !held) {
        slot.swap = true;
    }
}

void items(const CheatOptions& options, uint32_t manager, int karts, int kart, int thrower, uint32_t kinds) {
    for (int driver = 0; driver < 2; driver++) {
        Slot& slot = slots[kart][driver];
        const uint32_t stock = stock_of(manager, kart, driver);
        const uint32_t held = mem_r32(manager + kEquipped + kart * 8 + driver * 4);
        const uint32_t roulette = mem_r32(manager + kRoulettes + kart * 8 + driver * 4);
        if (!in_ram(roulette, 12)) continue;
        const uint8_t rolling = mem_r8(roulette + 6) & 3;
        if (held || rolling || mem_r32(stock) != kNoItem) slot.wait = kRefillDelay;
        if (in_ram(held, 0x80)) slot.last = mem_r32(held + kItemKind);
        if (held != slot.discarded) {
            slot.discarded = 0;
            if (held) slot.swap = false;
        }
        if (held || mem_r32(stock) != kNoItem) continue;
        uint32_t kind = options.item >= 0 ? uint32_t(options.item) : kNoItem;
        if (rolling & 1) {
            if (kind == kNoItem || mem_r16(roulette + 4) < mem_r32(kButtonDelay)) continue;
            if (!available(manager, karts, kart, kind, kinds)) continue;
            mem_w16(roulette + 4, 0);
            mem_w8(roulette + 6, uint8_t((mem_r8(roulette + 6) & ~1) | 2));
        } else {
            if (rolling || (!slot.swap && (!options.endless || driver != thrower))) continue;
            if (!slot.swap && slot.wait > 0 && --slot.wait > 0) continue;
            if (kind == kNoItem || !(kinds >> kind & 1)) kind = slot.last;
            if (!available(manager, karts, kart, kind, kinds)) continue;
        }
        slot.swap = false;
        mem_w32(stock, kind);
        mem_w8(stock + 4, 0);
        mem_w8(stock + 5, 0);
    }
}

void speed(float factor, uint32_t body, Speed& state) {
    if (state.body != body) state = {body, {}};
    for (size_t i = 0; i < std::size(kSpeeds); i++) {
        const uint32_t bits = mem_r32(body + kSpeeds[i]);
        if (bits == state.written[i]) continue;
        float value;
        memcpy(&value, &bits, 4);
        if (!std::isfinite(value) || value <= 0) continue;
        value *= factor;
        memcpy(&state.written[i], &value, 4);
        mem_w32(body + kSpeeds[i], state.written[i]);
    }
}
}  // namespace

void cheats_step(CheatOptions& options, const Race& race) {
    bool pressed = presses.exchange(0) != 0;
    const uint32_t kinds = allowed(race.mode);
    const uint32_t manager = mem_r32(kRaceManager), ctrl = mem_r32(kKartCtrl), objects = mem_r32(kItemManager);
    const bool usable = race.exists && !race.demo && race.players > 0 && in_ram(manager, 0x100) && in_ram(ctrl, 0x200);
    if (!usable || (!kinds && race.mode != kBombBattle)) {
        for (auto& kart : slots) kart[0] = kart[1] = {};
        if (!race.exists) std::fill(std::begin(speeds), std::end(speeds), Speed{});
        return;
    }
    const uint32_t info = mem_r32(manager + kInfo);
    if (!in_ram(info, 0x2A0)) return;
    const int karts = std::clamp<int>(int16_t(mem_r16(info + kKartCount)), 0, kKarts);
    const bool racing = race.phase == kRunning && race.run_state == kRunningRace && !race.paused;
    for (int kart = 0; kart < karts; kart++) {
        if (!mem_r32(info + kPads + kart * kKartInfoSize)) continue;
        const uint32_t body = mem_r32(ctrl + kBodies + kart * 4);
        if (!in_ram(body, 0x5C8)) continue;
        if (options.speed != 1.0f) speed(options.speed, body, speeds[kart]);
        if (racing && kinds && in_ram(objects, 0x828) && (options.item >= 0 || options.endless)) {
            const int thrower = mem_r8(body + kDriver) == 0 ? 1 : 0;
            if (pressed) next_item(options, objects, kart, thrower, kinds);
            pressed = false;
            items(options, objects, karts, kart, thrower, kinds);
        }
    }
}

void cheats_next_item() { presses.fetch_add(1); }

unsigned cheats_notice(int& kind) {
    const unsigned value = notices.load();
    kind = int(value & 0xFF);
    return value >> 8;
}

void cheats_frame(const Race& race) {
    static CheatOptions options = [] {
        CheatOptions chosen;
        const auto number = [](const char* name, int fallback) {
            const char* text = getenv(name);
            return text && *text ? atoi(text) : fallback;
        };
        chosen.item = std::clamp(number("OHANA_ITEM", -1), -1, int(kKinds) - 1);
        chosen.endless = number("OHANA_ENDLESS", 0) == 1;
        chosen.speed = std::clamp(number("OHANA_SPEED", 100), 100, 150) / 100.0f;
        fprintf(stderr, "[cheats] item=%d endless=%d speed=%.2f\n", chosen.item, chosen.endless, chosen.speed);
        return chosen;
    }();
    if (options.item < 0 && !options.endless && options.speed == 1.0f) return;
    cheats_step(options, race);
}

}  // namespace mkdd
