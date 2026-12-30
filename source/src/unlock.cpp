#include "unlock.h"

#include <cstdlib>
#include <memory>

#include "runtime.h"

extern const char* g_save_dir;

namespace mkdd {
namespace {
constexpr uint32_t kRecord = 0x803C5FE0;
constexpr uint32_t kKarts = kRecord + 0x4, kContent = kRecord + 0x6, kSaves = kRecord + 0x5D0;

std::unique_ptr<Unlocker> create() {
    if (!g_save_dir) return nullptr;
    const std::string root = g_save_dir;
    const char* setting = getenv("OHANA_UNLOCK");
    const bool on = setting && *setting == '1';
    std::error_code error;
    const std::string card = root + "/memcard_a.raw", copy = root + "/memcard_a-before-unlock.raw";
    if (on && std::filesystem::exists(card, error) && !std::filesystem::exists(copy, error)) {
        std::filesystem::copy_file(card, copy, error);
        fprintf(stderr, "[unlock] save copy: %s\n", error ? error.message().c_str() : "done");
        if (error) {
            std::filesystem::remove(copy, error);
            return nullptr;
        }
    }
    fprintf(stderr, "[unlock] everything unlocked: %s\n", on ? "yes" : "no");
    return std::make_unique<Unlocker>(root + "/unlock-original.txt", on);
}
}  // namespace

void unlock_frame() {
    static const std::unique_ptr<Unlocker> unlocker = create();
    if (!unlocker) return;
    const UnlockFlags now{mem_r16(kKarts), mem_r16(kContent)};
    const UnlockFlags next = unlocker->step(now, mem_r32(kSaves));
    if (next.karts != now.karts) mem_w16(kKarts, next.karts);
    if (next.content != now.content) mem_w16(kContent, next.content);
}

}  // namespace mkdd
