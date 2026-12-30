#define GCN_GAME_SUPPORT
#include "recomp.h"

typedef struct { double a, b; } PsPair;

uint32_t game_slow_read32(uint32_t a) { return LD32(a); }
uint32_t game_slow_read16(uint32_t a) { return LD16(a); }
uint32_t game_slow_read8(uint32_t a) { return LD8(a); }
uint64_t game_slow_read64(uint32_t a) { return LD64(a); }
void game_slow_write32(uint32_t a, uint32_t v) { ST32(a, v); }
void game_slow_write16(uint32_t a, uint32_t v) { ST16(a, v); }
void game_slow_write8(uint32_t a, uint32_t v) { ST8(a, v); }
void game_slow_write64(uint32_t a, uint64_t v) { ST64(a, v); }

static float power(uint32_t scale, int negative) {
    int n = (int)(scale & 0x3F);
    if (n & 0x20) n -= 64;
    const uint32_t bits = (uint32_t)(127 + (negative ? -n : n)) << 23;
    float f;
    memcpy(&f, &bits, 4);
    return f;
}

static double unpack(uint32_t type, float s, uint32_t ea, uint32_t index) {
    switch (type) {
    case 4: return (double)((float)(uint8_t)LD8(ea + index) * s);
    case 5: return (double)((float)(uint16_t)LD16(ea + index * 2) * s);
    case 6: return (double)((float)(int8_t)LD8(ea + index) * s);
    case 7: return (double)((float)(int16_t)LD16(ea + index * 2) * s);
    default: return LDF32(ea + index * 4);
    }
}

PsPair game_slow_psq_load(uint32_t ea, uint32_t gqr, int w) {
    const uint32_t type = (gqr >> 16) & 7;
    const float s = power(gqr >> 24, 1);
    PsPair pair;
    pair.a = unpack(type, s, ea, 0);
    pair.b = w ? 1.0 : unpack(type, s, ea, 1);
    return pair;
}

static float bound(float x, float low, float high) { return x < low ? low : (x > high ? high : x); }

static void pack(uint32_t type, float s, uint32_t ea, uint32_t index, double v) {
    const float f = (float)v * s;
    switch (type) {
    case 4: ST8(ea + index, (uint8_t)(int)bound(f, 0, 255)); break;
    case 5: ST16(ea + index * 2, (uint16_t)(int)bound(f, 0, 65535)); break;
    case 6: ST8(ea + index, (uint8_t)(int8_t)(int)bound(f, -128, 127)); break;
    case 7: ST16(ea + index * 2, (uint16_t)(int16_t)(int)bound(f, -32768, 32767)); break;
    default: STF32(ea + index * 4, v); break;
    }
}

void game_slow_psq_store(uint32_t ea, uint32_t gqr, int w, double a, double b) {
    const uint32_t type = gqr & 7;
    const float s = power(gqr >> 8, 0);
    pack(type, s, ea, 0, a);
    if (!w) pack(type, s, ea, 1, b);
}
