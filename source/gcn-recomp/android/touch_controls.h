#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "gx/gl.h"
#include "hw/pad.h"

namespace touch_controls {

struct Control {
    float x, y, r;
    uint16_t mask;
    float reach;
};

constexpr int kStick = 8, kKnob = 9, kItem = 9, kItemCell = 20, kCount = 10;
constexpr int kCell = 288, kColumns = 5, kRows = 5;
constexpr int kNameWidth = 480, kNameHeight = 96, kNameColumns = 3, kNameRows = 8;
constexpr int kAtlasWidth = kCell * kColumns, kAtlasHeight = kCell * kRows + kNameHeight * kNameRows;
constexpr float kReach = 1.42f, kKnobSize = 0.46f;

inline Control controls[kCount] = {
    {.860f, .760f, .0845f, PAD_A, 1.5f}, {.7827f, .760f, .065f, PAD_B, 1.5f},
    {.855f, .450f, .065f, PAD_X, 1.5f},  {.200f, .120f, .055f, PAD_Y, 1.2f},
    {.820f, .120f, .050f, PAD_Z, 1.35f}, {.090f, .120f, .062f, PAD_L, 1.45f},
    {.910f, .120f, .062f, PAD_R, 1.45f}, {.500f, .870f, .050f, PAD_START, 1.5f},
    {.180f, .760f, .128f, 0, 2.0f},      {.300f, .120f, .050f, 0, 1.5f}};
inline float opacity = 0.8f;
inline std::string atlas_path;
inline uint16_t pressed = 0;
inline int stick_finger = -1;
inline float knob_x = 0, knob_y = 0;
inline bool item_shown = false, item_down = false;
inline int item_taps = 0, item_name = -1, item_view = 0, item_screens = 1;
inline bool item_beside = false;

inline void load(const std::string& files) {
    atlas_path = files + "/touch-buttons.rgba";
    const char* text = getenv("OHANA_TOUCH");
    if (!text) return;
    float values[1 + kCount * 3];
    char* end = nullptr;
    for (float& value : values) {
        value = strtof(text, &end);
        if (end == text || !std::isfinite(value)) return;
        text = end;
    }
    opacity = std::clamp(values[0], 0.0f, 1.0f);
    for (int i = 0; i < kCount; ++i) {
        controls[i].x = std::clamp(values[1 + i * 3], 0.0f, 1.0f);
        controls[i].y = std::clamp(values[2 + i * 3], 0.0f, 1.0f);
        controls[i].r = std::clamp(values[3 + i * 3], 0.01f, 0.5f);
    }
}

template <class Touches>
void apply(const Touches& touches, float w, float h, PadState& pad) {
    const float side = std::min(w, h);
    const Control& stick = controls[kStick];
    bool held = false;
    for (const auto& touch : touches) held |= touch.id >= 0 && touch.id == stick_finger;
    if (!held) stick_finger = -1;
    const bool item_was_down = item_down;
    pressed = 0;
    item_down = false;
    knob_x = knob_y = 0;
    for (const auto& touch : touches) {
        if (touch.id < 0) continue;
        uint16_t mask = 0;
        if (touch.id != stick_finger)
            for (int i = 0; i < kStick; ++i) {
                const Control& control = controls[i];
                const float reach = control.r * side * control.reach;
                if (std::hypot(touch.x - control.x * w, touch.y - control.y * h) <= reach) mask |= control.mask;
            }
        const Control& item = controls[kItem];
        if (item_shown && !mask && touch.id != stick_finger &&
            std::hypot(touch.x - item.x * w, touch.y - item.y * h) <= item.r * side * item.reach) {
            item_down = true;
            continue;
        }
        const float vx = touch.x - stick.x * w, vy = touch.y - stick.y * h;
        if (stick_finger < 0 && !mask && std::hypot(vx, vy) <= stick.r * side * stick.reach) stick_finger = touch.id;
        if (touch.id != stick_finger) {
            pressed |= mask;
            continue;
        }
        const float distance = std::hypot(vx, vy), limit = 0.59f * stick.r * side;
        const float held_back = distance > limit ? limit / distance : 1.0f;
        knob_x = vx * held_back;
        knob_y = vy * held_back;
        float dx = std::clamp(vx / (1.44f * stick.r * side), -1.0f, 1.0f);
        float dy = std::clamp(-vy / (0.66f * stick.r * side), -1.0f, 1.0f);
        if (std::fabs(dx) < 0.12f) dx = 0;
        if (std::fabs(dy) < 0.12f) dy = 0;
        pad.stick_x = uint8_t(128 + dx * 127);
        pad.stick_y = uint8_t(128 + dy * 127);
    }
    pad.buttons |= pressed;
    if (item_down && !item_was_down) ++item_taps;
}

class Painter {
    GLuint program = 0, texture = 0, vao = 0, vbo = 0;
    GLint alpha = -1;
    bool tried = false, usable = false;

    static GLuint shader(GLenum type, const char* source) {
        const GLuint result = glCreateShader(type);
        glShaderSource(result, 1, &source, nullptr);
        glCompileShader(result);
        return result;
    }

    bool load_texture() {
        std::vector<uint8_t> pixels(size_t(kAtlasWidth) * kAtlasHeight * 4);
        FILE* file = fopen(atlas_path.c_str(), "rb");
        const bool complete = file && fread(pixels.data(), 1, pixels.size(), file) == pixels.size();
        if (file) fclose(file);
        if (!complete) {
            fprintf(stderr, "[touch] button picture missing\n");
            pixels.assign(pixels.size(), 0);
            for (int cell = 0; cell < kColumns * kRows; ++cell)
                for (int y = 0; y < kCell; ++y)
                    for (int x = 0; x < kCell; ++x) {
                        const float distance = std::hypot(x - kCell * 0.5f, y - kCell * 0.5f) * 2 * kReach / kCell;
                        if (distance > 1) continue;
                        const size_t at = (size_t(cell / kColumns * kCell + y) * kColumns * kCell + cell % kColumns * kCell + x) * 4;
                        const uint8_t value = distance > 0.9f ? 220 : 90;
                        for (int channel = 0; channel < 4; ++channel) pixels[at + channel] = value;
                    }
        }
        GLint alignment = 4, row = 0, buffer = 0;
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
        glGetIntegerv(GL_UNPACK_ROW_LENGTH, &row);
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &buffer);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kAtlasWidth, kAtlasHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 2);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glGenerateMipmap(GL_TEXTURE_2D);
        glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, row);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer);
        return true;
    }

    bool create() {
        const GLuint vertex = shader(GL_VERTEX_SHADER, GCN_GLSL_VERSION R"(
layout(location = 0) in vec4 corner;
out vec2 uv;
void main() { uv = corner.zw; gl_Position = vec4(corner.xy, 0.0, 1.0); }
)");
        const GLuint fragment = shader(GL_FRAGMENT_SHADER, GCN_GLSL_VERSION R"(
in vec2 uv;
uniform sampler2D buttons;
uniform float alpha;
out vec4 color;
void main() { color = texture(buttons, uv) * alpha; }
)");
        program = glCreateProgram();
        glAttachShader(program, vertex);
        glAttachShader(program, fragment);
        glLinkProgram(program);
        glDeleteShader(vertex);
        glDeleteShader(fragment);
        GLint linked = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        if (!linked) return false;
        alpha = glGetUniformLocation(program, "alpha");
        glUseProgram(program);
        glUniform1i(glGetUniformLocation(program, "buttons"), 0);
        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
        return load_texture();
    }

public:
    void draw(float w, float h, bool buttons) {
        GLint active = 0, bound = 0, sampler = 0;
        glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
        glGetIntegerv(GL_SAMPLER_BINDING, &sampler);
        if (!tried) {
            tried = true;
            usable = create();
        }
        if (usable) {
            std::vector<float> corners;
            corners.reserve(12 * 24);
            const float side = std::min(w, h);
            const auto add = [&](int cell, float x, float y, float r) {
                const float half = r * side * kReach;
                const float left = 2 * (x - half) / w - 1, right = 2 * (x + half) / w - 1;
                const float top = 1 - 2 * (y - half) / h, bottom = 1 - 2 * (y + half) / h;
                const float u = float(cell % kColumns) / kColumns, v = float(cell / kColumns * kCell) / kAtlasHeight;
                const float u1 = u + 1.0f / kColumns, v1 = v + float(kCell) / kAtlasHeight;
                corners.insert(corners.end(), {left, top, u, v, right, top, u1, v, left, bottom, u, v1,
                                               right, top, u1, v, right, bottom, u1, v1, left, bottom, u, v1});
            };
            const Control& stick = controls[kStick];
            if (buttons) {
                add(kStick, stick.x * w, stick.y * h, stick.r);
                add(kKnob + (stick_finger >= 0 ? 10 : 0), stick.x * w + knob_x * side / touch_side,
                    stick.y * h + knob_y * side / touch_side, stick.r * kKnobSize);
                if (item_shown)
                    add(kItemCell + (item_down ? 1 : 0), controls[kItem].x * w, controls[kItem].y * h, controls[kItem].r);
                for (int i = kStick - 1; i >= 0; --i)
                    add(i + (pressed & controls[i].mask ? 10 : 0), controls[i].x * w, controls[i].y * h, controls[i].r);
            }
            const GLsizei button_corners = GLsizei(corners.size() / 4);
            if (item_name >= 0 && item_name < kNameColumns * kNameRows) {
                // In the part of the screen of the player whose item it is: one above the other or side by side for two, else quarters.
                const bool quarters = item_screens > 2 || (item_screens == 2 && item_beside);
                const int line = item_screens < 2 ? 0 : quarters ? item_view / 2 : item_view;
                const float half = (item_screens > 1 ? 0.18f : 0.25f) * side, high = half * kNameHeight / kNameWidth;
                const float x = (quarters ? 0.25f + 0.5f * float(item_view % 2) : 0.5f) * w;
                const float y = (item_screens > 1 ? 0.15f + 0.5f * float(line) : 0.27f) * h;
                const float left = 2 * (x - half) / w - 1, right = 2 * (x + half) / w - 1;
                const float top = 1 - 2 * (y - high) / h, bottom = 1 - 2 * (y + high) / h;
                const float u = float(item_name % kNameColumns) / kNameColumns, u1 = u + 1.0f / kNameColumns;
                const float v = float(kCell * kRows + item_name / kNameColumns * kNameHeight) / kAtlasHeight;
                const float v1 = v + float(kNameHeight) / kAtlasHeight;
                corners.insert(corners.end(), {left, top, u, v, right, top, u1, v, left, bottom, u, v1,
                                               right, top, u1, v, right, bottom, u1, v1, left, bottom, u, v1});
            }
            glUseProgram(program);
            glUniform1f(alpha, opacity);
            glBindVertexArray(vao);
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            glBufferData(GL_ARRAY_BUFFER, corners.size() * sizeof(float), corners.data(), GL_STREAM_DRAW);
            glBindTexture(GL_TEXTURE_2D, texture);
            glBindSampler(0, 0);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            if (button_corners) glDrawArrays(GL_TRIANGLES, 0, button_corners);
            if (GLsizei(corners.size() / 4) > button_corners) {
                glUniform1f(alpha, 1.0f);
                glDrawArrays(GL_TRIANGLES, button_corners, GLsizei(corners.size() / 4) - button_corners);
            }
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }
        glBindTexture(GL_TEXTURE_2D, bound);
        glBindSampler(0, sampler);
        glActiveTexture(active);
    }
    float touch_side = 1;
};

inline Painter painter;

}  // namespace touch_controls
