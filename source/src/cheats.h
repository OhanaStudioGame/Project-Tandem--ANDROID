#pragma once
#include <cstdint>

namespace mkdd {

struct CheatOptions {
    int item = -1;
    bool endless = false;
    float speed = 1.0f;
};

struct Race;
void cheats_step(const CheatOptions& options, const Race& race);
void cheats_frame(const Race& race);

}  // namespace mkdd
