#pragma once
#include <android/native_window.h>
#include <dirent.h>
#include <dlfcn.h>
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "gx/gl.h"

namespace performance {

inline cpu_set_t big_cores, guest_cores, other_cores;
inline int big_count = 0;
constexpr int kPriority = -8;
inline std::atomic<unsigned> scene{0};

inline long read_number(const std::string& path) {
    long value = -1;
    if (FILE* file = fopen(path.c_str(), "r")) {
        if (fscanf(file, "%ld", &value) != 1) value = -1;
        fclose(file);
    }
    return value;
}

inline std::string cpu_path(int cpu) { return "/sys/devices/system/cpu/cpu" + std::to_string(cpu); }

inline void find_big_cores() {
    CPU_ZERO(&big_cores);
    const int count = std::min<int>(sysconf(_SC_NPROCESSORS_CONF), CPU_SETSIZE);
    std::vector<long> power(count);
    for (int cpu = 0; cpu < count; ++cpu) {
        power[cpu] = read_number(cpu_path(cpu) + "/cpu_capacity");
        if (power[cpu] <= 0) power[cpu] = read_number(cpu_path(cpu) + "/cpufreq/cpuinfo_max_freq");
    }
    if (power.empty()) return;
    const long low = *std::min_element(power.begin(), power.end());
    if (low <= 0) return;
    for (int cpu = 0; cpu < count; ++cpu)
        if (power[cpu] > low) {
            CPU_SET(cpu, &big_cores);
            ++big_count;
        }
    if (big_count < 4) big_count = 0;
    guest_cores = other_cores = big_cores;
    const int fastest = int(std::max_element(power.begin(), power.end()) - power.begin());
    if (std::count(power.begin(), power.end(), power[fastest]) == 1) {
        CPU_ZERO(&guest_cores);
        CPU_SET(fastest, &guest_cores);
        CPU_CLR(fastest, &other_cores);
    }
}

struct Usage {
    unsigned long long run = 0, wait = 0;
};

inline void report() {
    static std::map<int, Usage> previous;
    static auto last = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double, std::nano>(now - last).count();
    last = now;

    struct Line {
        double run, wait;
        int cpu;
        std::string name;
    };
    std::vector<Line> lines;
    std::map<int, Usage> current;
    DIR* tasks = opendir("/proc/self/task");
    if (!tasks) return;
    while (const dirent* entry = readdir(tasks)) {
        const int tid = atoi(entry->d_name);
        if (tid <= 0) continue;
        const std::string root = std::string("/proc/self/task/") + entry->d_name;
        char name[64] = "?";
        if (FILE* file = fopen((root + "/comm").c_str(), "r")) {
            if (fgets(name, sizeof(name), file)) name[strcspn(name, "\n")] = 0;
            fclose(file);
        }
        if (big_count && !strncmp(name, "ohana", 5)) {
            const cpu_set_t& cores = !strcmp(name, "ohana-guest") ? guest_cores : other_cores;
            sched_setaffinity(tid, sizeof(cores), &cores);
        }
        if (!strncmp(name, "ohana", 5) && strcmp(name, "ohana-vibration") && previous.find(tid) == previous.end()) {
            const int raised = setpriority(PRIO_PROCESS, static_cast<id_t>(tid), kPriority);
            fprintf(stderr, "[perf] %s priority=%d\n", name, raised);
        }
        Usage usage;
        if (FILE* file = fopen((root + "/schedstat").c_str(), "r")) {
            if (fscanf(file, "%llu %llu", &usage.run, &usage.wait) != 2) usage = {};
            fclose(file);
        }
        current[tid] = usage;
        const auto before = previous.find(tid);
        if (before == previous.end() || elapsed <= 0) continue;
        int cpu = -1;
        if (FILE* file = fopen((root + "/stat").c_str(), "r")) {
            char text[1024];
            if (fgets(text, sizeof(text), file))
                if (const char* field = strrchr(text, ')')) {
                    int index = 2;
                    for (++field; *field && index < 39; ++field)
                        if (*field == ' ') ++index;
                    cpu = atoi(field);
                }
            fclose(file);
        }
        lines.push_back({(usage.run - before->second.run) * 100.0 / elapsed,
                         (usage.wait - before->second.wait) * 100.0 / elapsed, cpu, name});
    }
    closedir(tasks);
    previous = std::move(current);
    std::sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) { return a.run > b.run; });
    std::string text;
    for (size_t i = 0; i < lines.size() && i < 9; ++i) {
        if (lines[i].run < 1.0) break;
        char part[128];
        snprintf(part, sizeof(part), " %s=%.0f%%/w%.0f%%/c%d", lines[i].name.c_str(), lines[i].run, lines[i].wait, lines[i].cpu);
        text += part;
    }
    std::string clocks;
    const int count = std::min<int>(sysconf(_SC_NPROCESSORS_CONF), 16);
    for (int cpu = 0; cpu < count; ++cpu)
        clocks += " " + std::to_string(read_number(cpu_path(cpu) + "/cpufreq/scaling_cur_freq") / 1000);

    static void* thermal = [] {
        auto acquire = reinterpret_cast<void* (*)()>(dlsym(RTLD_DEFAULT, "AThermal_acquireManager"));
        return acquire ? acquire() : nullptr;
    }();
    static auto heat = reinterpret_cast<int (*)(void*)>(dlsym(RTLD_DEFAULT, "AThermal_getCurrentThermalStatus"));
    fprintf(stderr, "[perf-cpu] scene=%u heat=%d%s | MHz%s\n", scene.load(), thermal && heat ? heat(thermal) : -1,
            text.c_str(), clocks.c_str());
}

inline void start() {
    find_big_cores();
    pthread_setname_np(pthread_self(), "ohana-render");
    const int affinity = big_count ? sched_setaffinity(0, sizeof(big_cores), &big_cores) : 1;
    std::thread([] {
        pthread_setname_np(pthread_self(), "journal");
        setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 10);
        if (big_count) {
            cpu_set_t small;
            CPU_ZERO(&small);
            for (int cpu = 0; cpu < sysconf(_SC_NPROCESSORS_CONF); ++cpu)
                if (!CPU_ISSET(cpu, &big_cores)) CPU_SET(cpu, &small);
            sched_setaffinity(0, sizeof(small), &small);
        }
        for (;;) {
            report();
            std::this_thread::sleep_for(std::chrono::seconds(4));
        }
    }).detach();
    const int priority = setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), kPriority);
    fprintf(stderr, "[perf] big cores=%d affinity=%d priority=%d\n", big_count, affinity, priority);
}

inline void request_sixty_hertz(ANativeWindow* window) {
    static auto set = reinterpret_cast<int32_t (*)(ANativeWindow*, float, int8_t)>([] {
        void* library = dlopen("libnativewindow.so", RTLD_NOW);
        void* symbol = library ? dlsym(library, "ANativeWindow_setFrameRate") : nullptr;
        if (!symbol) fprintf(stderr, "[perf] no frame rate request on this system\n");
        return symbol;
    }());
    fprintf(stderr, "[perf] 60 Hz request=%d\n", set ? set(window, 60.0f, 0) : -9999);
}

class GpuTimer {
    static constexpr GLenum kElapsed = 0x88BF, kDisjoint = 0x8FBB;
    GLuint query = 0;
    bool checked = false, supported = false, running = false, pending = false;
    unsigned frame = 0;

public:
    double worst = 0, sum = 0;
    unsigned samples = 0;

    void begin() {
        if (!checked) {
            checked = true;
            GLint count = 0;
            glGetIntegerv(GL_NUM_EXTENSIONS, &count);
            for (GLint i = 0; i < count; ++i)
                if (!strcmp(reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, i)), "GL_EXT_disjoint_timer_query")) supported = true;
            if (supported) glGenQueries(1, &query);
        }
        if (!supported) return;
        if (pending) {
            GLuint available = 0;
            glGetQueryObjectuiv(query, GL_QUERY_RESULT_AVAILABLE, &available);
            if (!available) return;
            GLuint elapsed = 0;
            GLint disjoint = 0;
            glGetQueryObjectuiv(query, GL_QUERY_RESULT, &elapsed);
            glGetIntegerv(kDisjoint, &disjoint);
            pending = false;
            if (!disjoint) {
                const double ms = elapsed / 1e6;
                worst = std::max(worst, ms);
                sum += ms;
                ++samples;
            }
        }
        if (++frame % 10) return;
        glBeginQuery(kElapsed, query);
        running = true;
    }
    void end() {
        if (!running) return;
        glEndQuery(kElapsed);
        running = false;
        pending = true;
    }
    void reset() {
        worst = sum = 0;
        samples = 0;
    }
};

}  // namespace performance
