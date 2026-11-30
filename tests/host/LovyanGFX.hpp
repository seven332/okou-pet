#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>

namespace lgfx { inline namespace v1 {
class LGFX_Sprite {
public:
    static constexpr int edge = 208;
    std::array<std::uint16_t, edge * edge> pixels{};

    void pushImage(int x, int y, int width, int height, const std::uint16_t* data)
    {
        assert(x == 0 && y >= 0 && y < edge && width == edge && height == 1);
        std::copy_n(data, width, pixels.data() + y * edge);
    }
};
} }
