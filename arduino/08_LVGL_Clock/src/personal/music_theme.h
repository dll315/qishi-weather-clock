#pragma once

#include <array>
#include <cstdint>

namespace local_music {

struct Theme {
    const char* name;
    uint32_t base, wash, panel, tile, muted, current, accent, onAccent;
    uint32_t waveLow, waveLight, waveHigh;
};

inline constexpr std::array<Theme,3> Themes = {{
    {"鸢尾",0x151429,0x373463,0x211f36,0x302b47,0xb5accf,0xfff1d9,0xffdfb6,0x342841,
        0x7d95ff,0xedddff,0xad77f5},
    {"海松",0x0b2125,0x1c534b,0x112c33,0x20414a,0xadc9c8,0xe2fff2,0xb0f6d9,0x153a35,
        0x4fb8c4,0xcefbe7,0x5c89f4},
    {"暮霞",0x28141d,0x643947,0x311e29,0x492c3b,0xd6aeb5,0xffe9d2,0xffc5ab,0x492737,
        0xee8e7d,0xffe2c1,0xd465a8},
}};

constexpr uint8_t themeIndex(uint8_t stored) {
    return stored < Themes.size() ? stored : 0;
}

} // namespace local_music
