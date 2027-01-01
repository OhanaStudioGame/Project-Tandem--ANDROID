#pragma once
#include <string>

bool game_library_load(const char* path, std::string& error);
// Whether the game file calls back for what two players side by side need.
bool game_library_has_split();
