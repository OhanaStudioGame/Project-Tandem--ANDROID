#pragma once
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>

namespace mkdd {

constexpr uint16_t kAllKarts = 0x1FFF;
constexpr uint16_t kAllContent = 0x019F;

struct UnlockFlags {
    uint16_t karts = 0, content = 0;
    bool complete() const { return (karts & kAllKarts) == kAllKarts && (content & kAllContent) == kAllContent; }
};

class Unlocker {
    std::string note;
    bool enabled = false, settled = false;
    uint32_t last_saves = 0;

    bool read(UnlockFlags& flags) const {
        FILE* file = fopen(note.c_str(), "r");
        if (!file) return false;
        unsigned karts = 0, content = 0;
        const bool valid = fscanf(file, "%x %x", &karts, &content) == 2;
        fclose(file);
        flags = {uint16_t(karts), uint16_t(content)};
        return valid;
    }
    bool write(UnlockFlags flags) const {
        const std::string part = note + ".part";
        FILE* file = fopen(part.c_str(), "w");
        if (!file) return false;
        const bool written = fprintf(file, "%x %x\n", flags.karts, flags.content & kAllContent) > 0;
        return (fclose(file) == 0) && written && rename(part.c_str(), note.c_str()) == 0;
    }

public:
    Unlocker(std::string path, bool on) : note(std::move(path)), enabled(on) {}

    UnlockFlags step(UnlockFlags now, uint32_t saves) {
        UnlockFlags saved;
        if (!enabled) {
            if (settled || !saves) return now;
            settled = true;
            if (!read(saved)) return now;
            if (now.complete()) return {saved.karts, uint16_t((now.content & ~kAllContent) | saved.content)};
            remove(note.c_str());
            return now;
        }
        const bool first_save = !last_saves && saves == 1 && now.complete();
        last_saves = saves;
        if (saves) {
            if (!now.complete()) {
                if (!write(now)) return now;
            } else if (!settled && !read(saved)) {
                if (!write(first_save ? UnlockFlags{} : now)) return now;
            }
            settled = true;
        }
        return {uint16_t(now.karts | kAllKarts), uint16_t(now.content | kAllContent)};
    }
};

void unlock_frame();

}  // namespace mkdd
