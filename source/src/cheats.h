#pragma once
#include <cstdint>

namespace mkdd {

struct CheatOptions {
    int item = -1;
    bool endless = false;
    float speed = 1.0f;
    int turbo = 0;
    bool invincible = false;
    float rivals = 1.0f;
    int course = 0;

    bool racing() const {
        return item >= 0 || endless || speed != 1.0f || turbo > 0 || invincible || rivals != 1.0f;
    }
};

struct Race;
void cheats_step(const CheatOptions& options, const Race& race);
void cheats_course(int course);
void cheats_frame(const Race& race);
// One bit per controller port: each player changes their own item.
void cheats_next_item(unsigned ports);
unsigned cheats_notice(int& kind, int& view, int& screens);

}  // namespace mkdd
