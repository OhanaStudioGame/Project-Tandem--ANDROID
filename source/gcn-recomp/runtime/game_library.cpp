#ifdef GCN_GAME_LIBRARY
#include "game_library.h"
#include "recomp.h"
#include <cstring>
#include <dlfcn.h>

extern "C" {
const RecompFunc* g_recomp_funcs;
uint32_t g_recomp_func_count;
uint32_t g_recomp_code_base, g_recomp_code_end;
const RecompModule g_recomp_modules[1] = {};
const uint32_t g_recomp_module_count = 0;
const RecompRel g_recomp_rels[1] = {};
const uint32_t g_recomp_rel_count = 0;
}

#define GAME_ORIGINALS(X) \
    X(OSSaveContext) \
    X(getPerspAspect__6SystemFv) \
    X(getPerspAspectDiv2__6SystemFv) \
    X(getPerspAspectDiv4__6SystemFv)

#define ORIGINAL(name) \
    static RecompFn original_##name; \
    extern "C" __attribute__((visibility("hidden"))) void orig_##name(CPU* c) { original_##name(c); }
GAME_ORIGINALS(ORIGINAL)
#undef ORIGINAL

bool game_library_load(const char* path, std::string& error) {
    void* library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!library) {
        const char* reason = dlerror();
        error = reason ? reason : "dlopen failed";
        return false;
    }
    const auto symbol = [&](const char* name) {
        void* address = dlsym(library, name);
        if (!address && error.empty()) error = std::string("missing symbol ") + name;
        return address;
    };
    const auto* abi = static_cast<const char*>(symbol("tandem_game_abi"));
    const auto* funcs = static_cast<const RecompFunc*>(symbol("g_recomp_funcs"));
    const auto* count = static_cast<const uint32_t*>(symbol("g_recomp_func_count"));
    const auto* base = static_cast<const uint32_t*>(symbol("g_recomp_code_base"));
    const auto* end = static_cast<const uint32_t*>(symbol("g_recomp_code_end"));
#define ORIGINAL(name) original_##name = reinterpret_cast<RecompFn>(symbol("orig_" #name));
    GAME_ORIGINALS(ORIGINAL)
#undef ORIGINAL
    if (!error.empty()) return false;
    if (strcmp(abi, GCN_DISC_ID "-" GCN_GAME_ABI) != 0) {
        error = std::string("game file ") + abi + ", application " GCN_DISC_ID "-" GCN_GAME_ABI;
        return false;
    }
    g_recomp_funcs = funcs;
    g_recomp_func_count = *count;
    g_recomp_code_base = *base;
    g_recomp_code_end = *end;
    return true;
}
#endif
