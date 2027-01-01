#pragma once

#include <stdint.h>

namespace DesktopUI {

constexpr unsigned long jelloDuration = 190;
constexpr unsigned long animationFrameInterval = 20;

// Interpolate integer pixel offsets with smoothstep between successive poses.
inline int jelloOffset(unsigned long elapsed, const int8_t (&poses)[6]) {
    if (elapsed >= jelloDuration) return poses[5];
    const unsigned scaled = elapsed * 5;
    const unsigned segment = scaled / jelloDuration;
    const int32_t t = (scaled % jelloDuration) * 256 / jelloDuration;
    const int32_t blend = t * t * (768 - 2 * t) / 65536;
    const int32_t offset = poses[segment] * (256 - blend) + poses[segment + 1] * blend;
    return (offset + (offset < 0 ? -128 : 128)) / 256;
}

struct JelloWindow {
    int x, y, width, height;
};

inline JelloWindow jelloWindow(int x, int y, int width, int height, unsigned long elapsed) {
    static constexpr int8_t horizontal[] = {5, 3, -2, 1, -1, 0};
    static constexpr int8_t vertical[] = {8, 3, -2, 1, 0, 0};
    static constexpr int8_t stretch[] = {4, 3, -2, 1, 0, 0};
    const int inset = jelloOffset(elapsed, horizontal);
    return {x + inset, y + jelloOffset(elapsed, vertical), width - 2 * inset,
            height + jelloOffset(elapsed, stretch)};
}

}  // namespace DesktopUI
