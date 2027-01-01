#pragma once

namespace mkdd {
// Two players share the screen side by side (OHANA_SPLIT=1) instead of one above the other.
bool side_by_side();
void side_by_side_frame();
float side_by_side_aspect(float aspect);
}  // namespace mkdd
