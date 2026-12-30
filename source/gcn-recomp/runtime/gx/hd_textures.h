#pragma once
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#ifdef __ANDROID__
#include <sched.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include "bcdec.h"

namespace gx::hd {

enum class Format { Rgba, Bc1, Bc2, Bc3, Bc7 };

struct Level {
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> data;
};
struct Image {
    Format format = Format::Rgba;
    std::vector<Level> levels;
    size_t bytes = 0;
};
struct Support {
    bool s3tc = false, bc7 = false;
};

constexpr uint32_t kMaxSide = 8192, kKeepSide = 1024, kKeepCompressed = 2048;

inline size_t block_bytes(Format format) { return format == Format::Bc1 ? 8 : 16; }
inline size_t level_bytes(Format format, uint32_t w, uint32_t h) {
    if (format == Format::Rgba) return size_t(w) * h * 4;
    return size_t((w + 3) / 4) * ((h + 3) / 4) * block_bytes(format);
}

inline bool read_file(const std::string& path, std::vector<uint8_t>& out) {
    FILE* file = fopen(path.c_str(), "rb");
    if (!file) return false;
    fseek(file, 0, SEEK_END);
    const long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    bool ok = size > 0 && size <= 256l * 1024 * 1024;
    if (ok) {
        out.resize(size_t(size));
        ok = fread(out.data(), 1, out.size(), file) == out.size();
    }
    fclose(file);
    return ok;
}

inline bool parse_dds(const std::vector<uint8_t>& in, Image& out) {
    const auto word = [&](size_t at) {
        uint32_t v;
        memcpy(&v, in.data() + at, 4);
        return v;
    };
    if (in.size() < 128 || word(0) != 0x20534444 || word(4) != 124) return false;
    uint32_t h = word(12), w = word(16), count = std::max(1u, word(28));
    const uint32_t flags = word(80), code = word(84), bits = word(88);
    if (!w || !h || w > kMaxSide || h > kMaxSide) return false;
    size_t at = 128;
    bool swap = false, opaque = false;
    if (flags & 4) {
        if (code == 0x31545844) out.format = Format::Bc1;
        else if (code == 0x33545844) out.format = Format::Bc2;
        else if (code == 0x35545844) out.format = Format::Bc3;
        else if (code == 0x30315844 && in.size() >= 148) {
            at = 148;
            switch (word(128)) {
            case 70: case 71: case 72: out.format = Format::Bc1; break;
            case 73: case 74: case 75: out.format = Format::Bc2; break;
            case 76: case 77: case 78: out.format = Format::Bc3; break;
            case 97: case 98: case 99: out.format = Format::Bc7; break;
            case 27: case 28: case 29: out.format = Format::Rgba; break;
            case 87: case 90: case 91: out.format = Format::Rgba; swap = true; break;
            default: return false;
            }
        } else return false;
    } else if ((flags & 0x40) && bits == 32) {
        out.format = Format::Rgba;
        if (word(92) == 0x00FF0000 && word(100) == 0x000000FF) swap = true;
        else if (word(92) != 0x000000FF || word(100) != 0x00FF0000) return false;
        opaque = !(flags & 1);
    } else return false;
    out.levels.clear();
    for (uint32_t i = 0; i < count && i < 16; ++i) {
        const size_t size = level_bytes(out.format, w, h);
        if (in.size() - at < size) break;
        Level level{w, h, std::vector<uint8_t>(in.begin() + at, in.begin() + at + size)};
        if (out.format == Format::Rgba)
            for (size_t p = 0; p < size; p += 4) {
                if (swap) std::swap(level.data[p], level.data[p + 2]);
                if (opaque) level.data[p + 3] = 255;
            }
        out.levels.push_back(std::move(level));
        at += size;
        if (w == 1 && h == 1) break;
        w = std::max(1u, w / 2);
        h = std::max(1u, h / 2);
    }
    return !out.levels.empty();
}

inline void decompress(Image& image) {
    if (image.format == Format::Rgba) return;
    const Format format = image.format;
    const Level& from = image.levels[0];
    Level to{from.w, from.h, std::vector<uint8_t>(size_t(from.w) * from.h * 4)};
    const uint8_t* block = from.data.data();
    for (uint32_t y = 0; y < from.h; y += 4)
        for (uint32_t x = 0; x < from.w; x += 4, block += block_bytes(format)) {
            uint8_t texels[64];
            switch (format) {
            case Format::Bc1: bcdec_bc1(block, texels, 16); break;
            case Format::Bc2: bcdec_bc2(block, texels, 16); break;
            case Format::Bc3: bcdec_bc3(block, texels, 16); break;
            default: bcdec_bc7(block, texels, 16); break;
            }
            const uint32_t columns = std::min(4u, from.w - x), rows = std::min(4u, from.h - y);
            for (uint32_t row = 0; row < rows; ++row)
                memcpy(&to.data[(size_t(y + row) * from.w + x) * 4], texels + row * 16, columns * 4);
        }
    image.format = Format::Rgba;
    image.levels.clear();
    image.levels.push_back(std::move(to));
}

inline Level halve(const Level& from) {
    Level to{std::max(1u, from.w / 2), std::max(1u, from.h / 2), {}};
    to.data.resize(size_t(to.w) * to.h * 4);
    for (uint32_t y = 0; y < to.h; ++y)
        for (uint32_t x = 0; x < to.w; ++x) {
            const uint32_t x0 = std::min(x * 2, from.w - 1), x1 = std::min(x * 2 + 1, from.w - 1);
            const uint32_t y0 = std::min(y * 2, from.h - 1), y1 = std::min(y * 2 + 1, from.h - 1);
            const uint8_t* texels[4] = {&from.data[(size_t(y0) * from.w + x0) * 4], &from.data[(size_t(y0) * from.w + x1) * 4],
                                        &from.data[(size_t(y1) * from.w + x0) * 4], &from.data[(size_t(y1) * from.w + x1) * 4]};
            uint32_t alpha = 0, color[3] = {}, plain[3] = {};
            for (const uint8_t* t : texels) {
                alpha += t[3];
                for (int c = 0; c < 3; ++c) {
                    color[c] += uint32_t(t[c]) * t[3];
                    plain[c] += t[c];
                }
            }
            uint8_t* out = &to.data[(size_t(y) * to.w + x) * 4];
            for (int c = 0; c < 3; ++c) out[c] = uint8_t(alpha ? (color[c] + alpha / 2) / alpha : (plain[c] + 2) / 4);
            out[3] = uint8_t((alpha + 2) / 4);
        }
    return to;
}

inline void prepare(Image& image, Support support, bool needs_mips) {
    const bool usable = image.format == Format::Rgba || (image.format == Format::Bc7 ? support.bc7 : support.s3tc);
    const bool blocks = image.format != Format::Rgba;
    if (blocks && (!usable || (needs_mips && image.levels.size() == 1))) decompress(image);
    const uint32_t keep = image.format == Format::Rgba ? kKeepSide : kKeepCompressed;
    while (image.levels.size() > 1 && std::max(image.levels[0].w, image.levels[0].h) > keep) image.levels.erase(image.levels.begin());
    if (image.format == Format::Rgba) {
        while (std::max(image.levels[0].w, image.levels[0].h) > keep) image.levels[0] = halve(image.levels[0]);
        if (image.levels.size() == 1)
            while (image.levels.back().w > 1 || image.levels.back().h > 1) image.levels.push_back(halve(image.levels.back()));
    }
    image.bytes = 0;
    for (const Level& level : image.levels) image.bytes += level.data.size();
}

using Decode = bool (*)(const std::string& path, Image& image);

class Pack {
    struct Request {
        uint32_t id, w, h;
        std::string path;
        bool mips;
    };
    struct Ready {
        uint32_t id;
        std::shared_ptr<const Image> image;
    };
    struct Kept {
        std::string key;
        std::shared_ptr<const Image> image;
    };
    static constexpr size_t kCacheBytes = 256u << 20;

    std::unordered_map<std::string, std::string> index;
    std::atomic<bool> indexed{false};
    Support support;
    Decode decode_png = nullptr;
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Request> requests;
    std::deque<Ready> ready;
    std::list<Kept> kept;
    size_t kept_bytes = 0;
    unsigned samples = 0;

    static std::string lower(std::string text) {
        for (char& c : text) c = char(tolower((unsigned char)c));
        return text;
    }

    void scan(const std::string& root) {
        size_t dds = 0, png = 0;
        std::error_code error;
        for (std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, error), last;
             !error && it != last; it.increment(error)) {
            std::error_code ignored;
            if (!it->is_regular_file(ignored)) continue;
            const std::string extension = lower(it->path().extension().string());
            if (extension != ".dds" && extension != ".png") continue;
            std::string key = lower(it->path().stem().string());
            if (key.rfind("tex1_", 0) != 0 || key.find("_mip") != std::string::npos) continue;
            if (key.size() > 4 && key.compare(key.size() - 4, 4, "_arb") == 0) key.resize(key.size() - 4);
            std::string& path = index[key];
            if (path.empty() || extension == ".dds") path = it->path().string();
        }
        for (const auto& entry : index) ++(lower(std::filesystem::path(entry.second).extension().string()) == ".dds" ? dds : png);
        fprintf(stderr, "[hd] pack: %zu dds, %zu png; gpu formats: s3tc=%d bc7=%d\n", dds, png, support.s3tc, support.bc7);
        indexed.store(true, std::memory_order_release);
    }

    std::shared_ptr<const Image> load(const Request& request) {
        const std::string key = request.path + (request.mips ? "|m" : "|");
        {
            std::lock_guard<std::mutex> lock(mutex);
            for (auto it = kept.begin(); it != kept.end(); ++it)
                if (it->key == key) {
                    kept.splice(kept.begin(), kept, it);
                    return kept.front().image;
                }
        }
        auto image = std::make_shared<Image>();
        bool ok;
        if (lower(std::filesystem::path(request.path).extension().string()) == ".dds") {
            std::vector<uint8_t> file;
            ok = read_file(request.path, file) && parse_dds(file, *image);
        } else {
            ok = decode_png(request.path, *image);
        }
        if (!ok) {
            fprintf(stderr, "[hd] unreadable: %s\n", std::filesystem::path(request.path).filename().c_str());
            return nullptr;
        }
        prepare(*image, support, request.mips);
        std::lock_guard<std::mutex> lock(mutex);
        kept.push_front({key, image});
        kept_bytes += image->bytes;
        while (kept_bytes > kCacheBytes && kept.size() > 1) {
            kept_bytes -= kept.back().image->bytes;
            kept.pop_back();
        }
        return image;
    }

    void work() {
#ifdef __ANDROID__
        pthread_setname_np(pthread_self(), "hd-textures");
        setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 10);
        cpu_set_t all;
        CPU_ZERO(&all);
        for (int cpu = 0; cpu < sysconf(_SC_NPROCESSORS_CONF) && cpu < CPU_SETSIZE; ++cpu) CPU_SET(cpu, &all);
        sched_setaffinity(0, sizeof(all), &all);
#endif
        for (;;) {
            Request request;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [this] { return !requests.empty(); });
                request = std::move(requests.front());
                requests.pop_front();
            }
            auto image = load(request);
            if (!image) continue;
            std::lock_guard<std::mutex> lock(mutex);
            ready.push_back({request.id, std::move(image)});
        }
    }

    const std::string* find(const std::string& name) const {
        auto it = index.find(name);
        return it == index.end() ? nullptr : &it->second;
    }
    static std::vector<std::string> split(const std::string& name) {
        std::vector<std::string> parts;
        for (size_t from = 0;;) {
            const size_t to = name.find('_', from);
            parts.push_back(name.substr(from, to - from));
            if (to == std::string::npos) return parts;
            from = to + 1;
        }
    }

    const std::string* match_exact(const std::string& name) const {
        if (const std::string* found = find(name)) return found;
        std::vector<std::string> parts = split(name);
        const bool mips = parts.size() > 2 && parts[2] == "m";
        const size_t hash = mips ? 3 : 2;
        if (parts.size() != hash + 3) return nullptr;
        const auto join = [&] {
            std::string text = parts[0];
            for (size_t i = 1; i < parts.size(); ++i) text += "_" + parts[i];
            return text;
        };
        const std::string texels = parts[hash], palette = parts[hash + 1];
        parts[hash + 1] = "$";
        if (const std::string* found = find(join())) return found;
        parts[hash + 1] = palette;
        parts[hash] = "$";
        return find(join());
    }

public:
    std::atomic<unsigned> matched{0}, missing{0}, applied{0};

    void start(const std::string& root, Support gpu, Decode png) {
        support = gpu;
        decode_png = png;
        std::thread([this, root] {
            scan(root);
            work();
        }).detach();
        std::thread([this] {
            while (!indexed.load(std::memory_order_acquire)) std::this_thread::sleep_for(std::chrono::milliseconds(20));
            work();
        }).detach();
    }

    const std::string* match(const std::string& name) const {
        if (const std::string* found = match_exact(name)) return found;
        std::string other = name;
        const size_t size_end = other.find('_', 5);
        if (size_end == std::string::npos) return nullptr;
        if (other.compare(size_end, 3, "_m_") == 0) other.erase(size_end, 2);
        else other.insert(size_end, "_m");
        return match_exact(other);
    }

    bool available() const { return indexed.load(std::memory_order_acquire); }

    void request(uint32_t id, const std::string& name, uint32_t w, uint32_t h, bool mips) {
        const std::string* path = match(name);
        ++(path ? matched : missing);
        if (samples < 12) {
            ++samples;
            fprintf(stderr, "[hd] %s %s\n", path ? "found" : "not in pack", name.c_str());
        }
        if (!path) return;
        {
            std::lock_guard<std::mutex> lock(mutex);
            requests.push_back({id, w, h, *path, mips});
        }
        wake.notify_one();
    }

    bool take(uint32_t& id, std::shared_ptr<const Image>& image) {
        std::lock_guard<std::mutex> lock(mutex);
        if (ready.empty()) return false;
        id = ready.front().id;
        image = std::move(ready.front().image);
        ready.pop_front();
        return true;
    }

    size_t waiting() {
        std::lock_guard<std::mutex> lock(mutex);
        return requests.size() + ready.size();
    }
};

}  // namespace gx::hd
