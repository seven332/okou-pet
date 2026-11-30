#include "avatar_clip.h"
#include "LovyanGFX.hpp"
#include "esp_heap_caps.h"

#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <fcntl.h>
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

void expect_closed(int fd)
{
    errno = 0;
    assert(fcntl(fd, F_GETFD) == -1 && errno == EBADF);
}

void test_failed_open(const char* path, std::size_t pack_size)
{
    const auto allocations = host_heap::live_allocations;
    AvatarClip clip;
    auto* file = std::fopen(path, "rb");
    assert(file);
    const auto fd = fileno(file);
    host_heap::allocations_before_failure = 2;
    assert(!clip.open(file, nullptr, pack_size));
    host_heap::allocations_before_failure = -1;
    expect_closed(fd);
    assert(host_heap::live_allocations == allocations);

    file = std::fopen(path, "rb");
    assert(file);
    const auto short_fd = fileno(file);
    assert(!clip.open(file, nullptr, 12));
    expect_closed(short_fd);
}
}

int main(int argc, char** argv)
{
    assert(argc == 2);
    std::ifstream input(argv[1], std::ios::binary);
    std::vector<std::uint8_t> pack{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    assert(!pack.empty());
    test_failed_open(argv[1], pack.size());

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
    const auto allocations = host_heap::live_allocations;
    AvatarClip corrupt;
    assert(corrupt.open(nullptr, pack.data(), pack.size()));
    assert(corrupt.verify_track(pet::Idle));
    assert(!corrupt.verify_track(pet::Faint));
    assert(!corrupt.valid());
    assert(host_heap::live_allocations == allocations);

    auto* bad_file = std::tmpfile();
    assert(bad_file && std::fwrite(pack.data(), 1, pack.size(), bad_file) == pack.size());
    const auto bad_fd = fileno(bad_file);
    assert(corrupt.open(bad_file, nullptr, pack.size()));
    expect_frame(corrupt, pet::Idle, 0);
    assert(!corrupt.advance(pet::Faint));
    expect_closed(bad_fd);
    assert(host_heap::live_allocations == allocations);
}
