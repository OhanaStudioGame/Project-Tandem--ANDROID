// Two players side by side instead of one above the other.
//
// The cameras take their place from tables (SystemData's two-screen viewports and scissors), rewritten here. The 2D
// layer, the camera distances and Lakitu have settings for two flat screens and for four quarters: half a screen is as
// wide as a quarter, so they are given the four-screen count while they run, with the two players on the upper
// quarters. Their rank and lap, at the bottom of each quarter, use the panes of the lower ones.
#include "side_by_side.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "display_config.h"
#include "game_library.h"
#include "recomp.h"
#include "runtime.h"

namespace {
constexpr uint32_t kRaceManager = 0x803D5628, kKartCtrl = 0x803D63C8, kCameras = 0x200;
constexpr uint32_t kDirector = 0x18, kZoomWinner = 0x2C, kInfo = 0x38, kMode = 0x08, kPlayers = 0x1E, kScreens = 0x20;
constexpr uint32_t kViewports2 = 0x8035C868, kScissors2 = 0x8035C888, kViewports4 = 0x8035C8A8, kScissors4 = 0x8035C8E8;
constexpr uint32_t kViewData = 0x8036ADF0, kViewDataSize = 0x28;
constexpr uint32_t kLapTags = 0x80336CD0, kLapRow = 0x20, kRankTags = 0x80337140, kRankRow = 0x40;
constexpr uint32_t kCamX = 0xEC, kCamY = 0xF0, kCamViewX = 0xF4, kCamViewY = 0xF8;
constexpr uint32_t kCamWidth = 0x128, kCamHeight = 0x12C, kCamViewWidth = 0x140, kCamViewHeight = 0x144, kCamAspect = 0x168;
constexpr uint32_t kFirstLapTag = 0x6D31, kFirstLapTagEnd = 0x5F6C6170, kThirdLapTag = 0x6D33;  // "m1" "_lap", "m3"
constexpr float kZoomStep = 6;

bool in_ram(uint32_t a, uint32_t size) { return a >= 0x80000000u && a + size <= 0x80000000u + RAM_SIZE && !(a & 3); }
float read_float(uint32_t a) { const uint32_t bits = mem_r32(a); float v; memcpy(&v, &bits, 4); return v; }
void write_float(uint32_t a, float v) { uint32_t bits; memcpy(&bits, &v, 4); mem_w32(a, bits); }

bool wanted() {
    static const bool value = [] {
        const char* text = getenv("OHANA_SPLIT");
        const bool chosen = text && *text == '1';
#ifdef GCN_GAME_LIBRARY
        if (chosen && !game_library_has_split()) {
            fprintf(stderr, "[split] this game file cannot show two players side by side\n");
            return false;
        }
#endif
        if (chosen) fprintf(stderr, "[split] two players side by side\n");
        return chosen;
    }();
    return value;
}

uint32_t race_info() {
    const uint32_t manager = mem_r32(kRaceManager);
    if (!in_ram(manager, 0x100)) return 0;
    const uint32_t info = mem_r32(manager + kInfo);
    return in_ram(info, 0x2A0) ? info : 0;
}

// How many wrapped functions are running, and the count they see.
int faked = 0;

bool two_screens(uint32_t info) {
    return info && (faked || mem_r16(info + kScreens) == 2) && int16_t(mem_r16(info + kPlayers)) >= 2;
}

struct Screens {
    uint32_t info = 0;
    uint16_t before = 0;
    explicit Screens(uint16_t count) {
        if (!wanted()) return;
        const uint32_t found = race_info();
        if (!two_screens(found)) return;
        info = found;
        before = mem_r16(info + kScreens);
        mem_w16(info + kScreens, count);
        ++faked;
    }
    ~Screens() {
        if (!info) return;
        mem_w16(info + kScreens, before);
        --faked;
    }
};

void swap_words(uint32_t a, uint32_t b, uint32_t size) {
    for (uint32_t i = 0; i < size; i += 4) {
        const uint32_t word = mem_r32(a + i);
        mem_w32(a + i, mem_r32(b + i));
        mem_w32(b + i, word);
    }
}

// The names the 2D layer looks its panes up by: the upper players' rank and lap become the lower ones'.
void lower_panes(bool lower) {
    if (mem_r32(kLapTags + 4) != kFirstLapTagEnd) return;
    const uint32_t first = mem_r32(kLapTags);
    if (first != kFirstLapTag && first != kThirdLapTag) return;
    if ((first == kThirdLapTag) == lower) return;
    swap_words(kLapTags, kLapTags + 2 * kLapRow, 2 * kLapRow);
    swap_words(kRankTags, kRankTags + 2 * kRankRow, 2 * kRankRow);
}

float widened(float aspect) { return display_widescreen() ? aspect * display_output_aspect() * 0.75f : aspect; }
}  // namespace

namespace mkdd {
bool side_by_side() { return wanted(); }

float side_by_side_aspect(float aspect) {
    if (!wanted()) return aspect;
    const float width = read_float(kViewports2 + 8), height = read_float(kViewports2 + 12);
    return width > 0 && height > 0 ? width / height : aspect;
}

void side_by_side_frame() {
    if (!wanted()) return;
    const float top = read_float(kViewports4 + 4), bottom = read_float(kViewports4 + 0x20 + 4);
    const float height = bottom + read_float(kViewports4 + 0x20 + 12) - top;
    const uint32_t cut = mem_r32(kScissors4 + 0x20 + 4) + mem_r32(kScissors4 + 0x20 + 12) - mem_r32(kScissors4 + 4);
    if (!(height > 0) || !cut || cut > 1024) return;  // not filled yet
    for (uint32_t i = 0; i < 2; i++) {
        for (uint32_t j = 0; j < 12; j += 4) {
            mem_w32(kViewports2 + i * 16 + j, mem_r32(kViewports4 + i * 16 + j));
            mem_w32(kScissors2 + i * 16 + j, mem_r32(kScissors4 + i * 16 + j));
        }
        write_float(kViewports2 + i * 16 + 12, height);
        mem_w32(kScissors2 + i * 16 + 12, cut);
        // The data for one of the upper quarters, twice as high.
        const uint32_t to = kViewData + (1 + i) * kViewDataSize, from = kViewData + (3 + i) * kViewDataSize;
        for (uint32_t j = 0; j < kViewDataSize; j += 4) mem_w32(to + j, mem_r32(from + j));
        write_float(to + 12, 480.0f);
        write_float(to + 16, 304.0f / 480.0f);
    }
}
}  // namespace mkdd

#define SPLIT_HOOK(name, count) \
    extern "C" void orig_##name(CPU* c); \
    extern "C" void hle_##name(CPU* c) { \
        const Screens screens(count); \
        orig_##name(c); \
    }

SPLIT_HOOK(reset__10J2DManagerFv, 4)
SPLIT_HOOK(calc__10J2DManagerFv, 4)
SPLIT_HOOK(calcParticle__10J2DManagerFv, 4)
SPLIT_HOOK(fn_8012434C, 4)  // J2DManager::draw
SPLIT_HOOK(fn_80176B0C, 4)  // the count before the start
SPLIT_HOOK(fn_80176C0C, 4)
SPLIT_HOOK(SetFovyData__7KartCamFv, 4)
SPLIT_HOOK(InitCamSetting__8KartBodyFv, 4)
SPLIT_HOOK(setWinnerPosition__13GeoRabbitMarkFv, 4)
SPLIT_HOOK(fn_801A5738, 4)  // the shine above the kart that holds it
SPLIT_HOOK(fn_801A5B3C, 4)
SPLIT_HOOK(fn_80250778, 4)  // TJugem::getScreenType
// The wipes cover each player's own screen: there are two.
SPLIT_HOOK(__ct__11WipeManagerFP7JKRHeap, 2)
SPLIT_HOOK(reset__11WipeManagerFv, 2)
SPLIT_HOOK(calc__11WipeManagerFv, 2)
SPLIT_HOOK(draw__11WipeManagerFv, 2)
SPLIT_HOOK(setWipe__11WipeManagerFiisssQ28JUtility6TColor, 2)
#undef SPLIT_HOOK

extern "C" void orig___ct__10J2DManagerFP7JKRHeap(CPU* c);
extern "C" void hle___ct__10J2DManagerFP7JKRHeap(CPU* c) {
    if (wanted()) lower_panes(two_screens(race_info()));
    const Screens screens(4);
    orig___ct__10J2DManagerFP7JKRHeap(c);
}

// The end of a battle: the winner's screen grows over the other one. The game grows it downwards or upwards and waits
// for it to fill the whole screen.
extern "C" void orig_SetVictoryScreenPort__7KartCamFUc(CPU* c);
extern "C" void hle_SetVictoryScreenPort__7KartCamFUc(CPU* c) {
    const uint32_t camera = c->r[3], view = c->r[4] & 0xFF;
    const uint32_t info = wanted() ? race_info() : 0;
    const uint32_t director = info ? mem_r32(mem_r32(kRaceManager) + kDirector) : 0;
    const int winner = in_ram(director, 0x48) ? int16_t(mem_r16(director + kZoomWinner)) : -1;
    const uint32_t mode = info ? mem_r32(info + kMode) : 0;
    const uint32_t ctrl = mem_r32(kKartCtrl);
    if (!two_screens(info) || winner < 0 || winner > 1 || view > 1 || mode < 2 || mode > 7 || !in_ram(camera, 0x294) ||
        !in_ram(ctrl, kCameras + 8)) {
        orig_SetVictoryScreenPort__7KartCamFUc(c);
        return;
    }
    const float half = read_float(kViewports2 + 8), height = read_float(kViewports2 + 12);
    const float gap = read_float(kViewports2 + 0x10) - half, full = 2 * half + gap;
    float width = read_float(camera + kCamWidth);
    orig_SetVictoryScreenPort__7KartCamFUc(c);
    if (int(view) == winner) {
        width = std::min(width + kZoomStep, full);
    } else {
        const uint32_t other = mem_r32(ctrl + kCameras + uint32_t(winner) * 4);
        const float taken = in_ram(other, 0x294) ? read_float(other + kCamWidth) : half;
        width = std::max(0.0f, full - taken - gap);
    }
    const uint32_t x = view == 0 ? 0 : uint32_t(full - width);
    mem_w32(camera + kCamX, x);
    mem_w32(camera + kCamViewX, x);
    mem_w32(camera + kCamY, mem_r32(kScissors2 + 4));
    mem_w32(camera + kCamViewY, uint32_t(int(read_float(kViewports2 + 4))));
    write_float(camera + kCamWidth, width);
    write_float(camera + kCamViewWidth, std::max(width, 0.01f));
    write_float(camera + kCamHeight, height);
    write_float(camera + kCamViewHeight, height);
    if (width > 0) write_float(camera + kCamAspect, widened(width / height));
}
