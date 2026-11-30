#include "avatar_clip.h"
#include "LovyanGFX.hpp"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

namespace {
constexpr int kFixtureFrames = 12;

void expect_frame(AvatarClip& clip, pet::Mood mood, int index, bool at_end = false)
{
    assert(clip.advance(mood));
    assert(clip.at_end() == at_end);
    lgfx::LGFX_Sprite canvas;
    constexpr int edge = lgfx::LGFX_Sprite::edge;
    clip.draw(canvas, {0, 0, edge, edge}, false);
    const int center = 94 + index * 5 + mood % 4;
    for (int y = 0; y < edge; ++y) {
        for (int x = 0; x < edge; ++x) {
            const auto dx = x - center;
            const auto dy = y - 104;
            const auto expected = dx * dx + dy * dy < 34 * 34 ? 0x7acd : 0xffbe;
            assert(canvas.pixels[y * edge + x] == expected);
        }
    }
}

void expect_cycle(AvatarClip& clip, pet::Mood mood)
{
    for (int index = 0; index < kFixtureFrames; ++index) expect_frame(clip, mood, index);
    for (int index = kFixtureFrames - 2; index >= 0; --index) expect_frame(clip, mood, index, index == 0);
    expect_frame(clip, mood, 1);
}

std::uint32_t track_offset(const std::vector<std::uint8_t>& pack, pet::Mood mood)
{
    const auto offset = 12 + mood * 4;
    std::uint32_t result = 0;
    for (int byte = 0; byte < 4; ++byte) {
        result |= static_cast<std::uint32_t>(pack.at(offset + byte)) << (byte * 8);
    }
    return result;
}
}

int main(int argc, char** argv)
{
    assert(argc == 2);
    std::ifstream input(argv[1], std::ios::binary);
    std::vector<std::uint8_t> pack{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    assert(!pack.empty());

    AvatarClip installed;
    assert(installed.open(std::fopen(argv[1], "rb"), nullptr, pack.size()));
    expect_cycle(installed, pet::Idle);
    expect_cycle(installed, pet::Happy);
    expect_cycle(installed, pet::Idle);

    AvatarClip embedded;
    assert(embedded.open(nullptr, pack.data(), pack.size()));
    for (int mood = 0; mood < pet::MoodCount; ++mood) {
        assert(embedded.verify_track(static_cast<pet::Mood>(mood)));
    }
    expect_cycle(embedded, pet::Faint);

    // Keep the header and record lengths intact while corrupting a later compressed track.
    const auto last = track_offset(pack, pet::Faint);
    pack.at(last + 4) = 0;
    AvatarClip corrupt;
    assert(corrupt.open(nullptr, pack.data(), pack.size()));
    assert(corrupt.verify_track(pet::Idle));
    assert(!corrupt.verify_track(pet::Faint));
    assert(!corrupt.valid());
}
