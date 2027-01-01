#pragma once

#include <android/input.h>
#include <android/native_activity.h>

#include "hw/pad.h"

bool android_gamepad_event(ANativeActivity* activity, const AInputEvent* event);
// Adds the controller playing on a port (0-3). Ports 1-3 are connected only while one plays there; port 0 also
// takes everything that has no port of its own.
void android_gamepad_merge(int port, PadState& pad);
void android_gamepad_clear();
// The players who pressed the button that changes their item, one bit per port.
unsigned android_gamepad_take_item();
void android_gamepad_item_shoulder(bool enabled);
