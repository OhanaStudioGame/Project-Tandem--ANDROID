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
constexpr uint32_t kPadPort = 0x7C;
constexpr uint32_t kStock = 0x24C, kEquipped = 0x2CC, kHearts = 0x33C, kRoulettes = 0x35C, kFree = 0x4F0;
constexpr uint32_t kItemKind = 0x7C, kNoItem = 16, kKinds = 22;
constexpr int kPorts = 4, kKarts = 8, kRefillDelay = 45, kRunningRace = 2;
constexpr uint32_t kRaceItems = 0x2EFFFF;
constexpr uint32_t kBattleItems = 0x2E817F;
constexpr uint32_t kLightning = 1u << 10;
constexpr uint32_t kItemState = 0x118, kInHand = 1;
constexpr uint32_t kDiscard = 0x802146E0, kDiscardGroup = 0x802151FC;
constexpr uint32_t kSmallData = 0x803DB240, kSmallConstants = 0x803DE3E0;
constexpr int kOrder[] = {5, 18, 12, 6, 0, 17, 1, 2, 19, 13, 3, 4, 15, 8, 7, 21, 11, 14, 10};
constexpr uint32_t kSpeeds[] = {0x3F0, 0x3F4, 0x3F8, 0x3FC, 0x51C, 0x520, 0x524};

constexpr uint32_t kStatusHigh = 0x570, kStatusLow = 0x574, kTurboLength = 0x5A0, kStar = 0xD4;
constexpr uint32_t kTurboRunning = 0x200, kBoostHigh = 0x600, kBoostLow = 0x2002D000, kStarred = 0x40000;
constexpr int kStarTime = 450, kStarGap = 5;
constexpr float kStarSpeed = 1.2f;
constexpr uint32_t kCourses = 0x8033C0B8;
constexpr int kCourseSize = 12;
constexpr uint8_t kCourseIds[16] = {0x24, 0x22, 0x21, 0x32, 0x28, 0x25, 0x23, 0x2A,
                                    0x33, 0x29, 0x26, 0x2D, 0x2B, 0x2C, 0x2F, 0x31};

struct Slot {
    uint32_t last = kNoItem;
    int wait = 0;
    bool swap = false;
    uint32_t discarded = 0;
};
struct Speed {
    uint32_t body = 0;
    uint32_t written[std::size(kSpeeds)] = {};
    float base[std::size(kSpeeds)] = {};
    uint16_t turbo_written = 0;
    int star_gap = 0;
};
Slot slots[kKarts][2];
Speed speeds[kKarts];
std::atomic<unsigned> presses{0}, notices{0};
int chosen_items[kPorts];

bool in_ram(uint32_t a, uint32_t size) { return a >= 0x80000000u && a + size <= 0x80000000u + RAM_SIZE && !(a & 3); }

int port_of(uint32_t pad) {
    if (!in_ram(pad, kPadPort + 4)) return -1;
    const int port = int16_t(mem_r16(pad + kPadPort));
    return port >= 0 && port < kPorts ? port : -1;
}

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

void next_item(const CheatOptions& options, int& item, int view, int screens, uint32_t manager, int kart, int thrower, uint32_t kinds) {
    Slot& slot = slots[kart][thrower];
    const uint32_t held = mem_r32(manager + kEquipped + kart * 8 + thrower * 4);
    const bool holding = in_ram(held, 0x120);
    const int now = item >= 0 ? item : int(holding ? mem_r32(held + kItemKind) : slot.last);
    const size_t count = std::size(kOrder);
    size_t at = std::find(std::begin(kOrder), std::end(kOrder), now) - std::begin(kOrder);
    if (at == count) at = count - 1;
    for (size_t i = 0; i < count; i++) {
        at = (at + 1) % count;
        if (kinds >> kOrder[at] & 1) break;
    }
    item = kOrder[at];
    notices.store(((notices.load() >> 12) + 1) << 12 | unsigned(std::clamp(screens, 1, 4) - 1) << 8 | unsigned(view & 3) << 6 | unsigned(item));
    if (slot.discarded == held && held) return;
    if (holding && mem_r32(held + kItemState) == kInHand) {
        slot.discarded = held;
        slot.swap = true;
        discard(held);
    } else if (options.endless && !held) {
        slot.swap = true;
    }
}

void items(const CheatOptions& options, int item, uint32_t manager, int karts, int kart, int thrower, uint32_t kinds) {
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
        uint32_t kind = item >= 0 ? uint32_t(item) : kNoItem;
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
    for (size_t i = 0; i < std::size(kSpeeds); i++) {
        const uint32_t bits = mem_r32(body + kSpeeds[i]);
        if (bits != state.written[i] || !state.base[i]) {
            float value;
            memcpy(&value, &bits, 4);
            if (!std::isfinite(value) || value <= 0) continue;
            state.base[i] = value;
        }
        const float value = state.base[i] * factor;
        memcpy(&state.written[i], &value, 4);
        if (state.written[i] != bits) mem_w32(body + kSpeeds[i], state.written[i]);
    }
}

bool star(uint32_t body, Speed& state, bool wanted) {
    const uint32_t object = mem_r32(body + kStar);
    if (!in_ram(object, 8)) return false;
    const uint32_t status = mem_r32(body + kStatusLow);
    const uint16_t time = mem_r16(object + 6);
    const bool real = time > 0 && time <= kStarTime;
    if (status & kStarred) {
        if (real) {
            state.star_gap = kStarGap;
            return false;
        }
        if (wanted) mem_w16(object + 6, 0);
        else mem_w32(body + kStatusLow, status & ~kStarred);
        return wanted;
    }
    if (!wanted) return false;
    if (state.star_gap > 0) {
        --state.star_gap;
        return false;
    }
    mem_w16(object + 6, 0);
    mem_w32(body + kStatusLow, status | kStarred);
    return true;
}

void player(const CheatOptions& options, uint32_t body, Speed& state, bool racing, bool paused) {
    float factor = options.speed;
    const uint32_t high = mem_r32(body + kStatusHigh), low = mem_r32(body + kStatusLow);
    if (options.turbo > 0) {
        const uint16_t length = mem_r16(body + kTurboLength);
        if (length && length != state.turbo_written) {
            state.turbo_written = uint16_t(std::min(length * (options.turbo + 1), 240));
            mem_w16(body + kTurboLength, state.turbo_written);
        }
        if (high & kTurboRunning) factor *= options.turbo > 1 ? 1.3f : 1.15f;
    }
    if (options.invincible && !paused && star(body, state, racing) && !(high & kBoostHigh) && !(low & kBoostLow))
        factor /= kStarSpeed;
    speed(factor, body, state);
}
}  // namespace

void cheats_step(const CheatOptions& options, const Race& race) {
    const unsigned pressed = presses.exchange(0);
    static bool prepared = false;
    if (!prepared) std::fill(std::begin(chosen_items), std::end(chosen_items), options.item);
    prepared = true;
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
    int humans = 0;
    for (int kart = 0; kart < karts; kart++) {
        const uint32_t pads = info + kPads + kart * kKartInfoSize;
        const int view = mem_r32(pads) ? humans++ : 0;
        const uint32_t body = mem_r32(ctrl + kBodies + kart * 4);
        if (!in_ram(body, 0x5C8)) continue;
        if (speeds[kart].body != body) {
            speeds[kart] = {};
            speeds[kart].body = body;
        }
        if (!mem_r32(pads)) {
            if (options.rivals != 1.0f) speed(options.rivals, body, speeds[kart]);
            continue;
        }
        if (options.speed != 1.0f || options.turbo > 0 || options.invincible)
            player(options, body, speeds[kart], racing, race.paused);
        if (racing && kinds && in_ram(objects, 0x828) && (options.item >= 0 || options.endless)) {
            const int thrower = mem_r8(body + kDriver) == 0 ? 1 : 0;
            const int first = port_of(mem_r32(pads)), second = port_of(mem_r32(pads + 8));
            const int owner = first >= 0 ? first : std::min(view, kPorts - 1);
            int& item = chosen_items[owner];
            if (pressed >> owner & 1 || (second >= 0 && pressed >> second & 1))
                next_item(options, item, view, race.screens, objects, kart, thrower, kinds);
            items(options, item, objects, karts, kart, thrower, kinds);
        }
    }
}

void cheats_next_item(unsigned ports) { presses.fetch_or(ports); }

unsigned cheats_notice(int& kind, int& view, int& screens) {
    const unsigned value = notices.load();
    kind = int(value & 0x3F);
    view = int(value >> 6 & 3);
    screens = int(value >> 8 & 3) + 1;
    return value >> 12;
}

void cheats_course(int course) {
    if (course < 1 || course > 16) return;
    const int index = course - 1, first = index & ~3;
    if (index == first) return;
    const uint32_t from = kCourses + index * kCourseSize, to = kCourses + first * kCourseSize;
    if (mem_r32(from) != kCourseIds[index] || mem_r32(to) != kCourseIds[first]) return;
    for (int i = 0; i < kCourseSize; i += 4) {
        const uint32_t chosen = mem_r32(from + i);
        mem_w32(from + i, mem_r32(to + i));
        mem_w32(to + i, chosen);
    }
    fprintf(stderr, "[cheats] course %d starts its cup\n", course);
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
        chosen.turbo = std::clamp(number("OHANA_TURBO", 0), 0, 2);
        chosen.invincible = number("OHANA_INVINCIBLE", 0) == 1;
        chosen.rivals = std::clamp(number("OHANA_RIVALS", 100), 100, 130) / 100.0f;
        chosen.course = std::clamp(number("OHANA_COURSE", 0), 0, 16);
        fprintf(stderr, "[cheats] item=%d endless=%d speed=%.2f turbo=%d invincible=%d rivals=%.2f course=%d\n", chosen.item,
                chosen.endless, chosen.speed, chosen.turbo, chosen.invincible, chosen.rivals, chosen.course);
        return chosen;
    }();
    cheats_course(options.course);
    if (options.racing()) cheats_step(options, race);
}

}  // namespace mkdd
