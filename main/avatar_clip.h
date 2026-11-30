#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "pet.h"

namespace lgfx { inline namespace v1 { class LGFX_Sprite; } }

class AvatarClip {
public:
    AvatarClip() = default;
    AvatarClip(const AvatarClip&) = delete;
    AvatarClip& operator=(const AvatarClip&) = delete;
    ~AvatarClip();

    // Takes ownership of file, including when opening fails.
    bool open(FILE* file, const std::uint8_t* memory, std::size_t length);
    bool verify_track(pet::Mood mood);
    bool advance(pet::Mood mood);
    bool at_end() const { return valid_ && completed_cycle_; }
    bool valid() const { return valid_; }
    std::uint32_t interval_us() const { return 1000000 / fps_; }
    std::uint16_t background() const { return valid_ && index_ >= 0 ? palette_[background_] : 0xffbe; }
    void draw(lgfx::LGFX_Sprite& canvas, pet::Rect rect, bool dim) const;

private:
    static constexpr int kEdge = 208;
    static constexpr int kPixels = kEdge * kEdge;
    static constexpr int kPaletteCount = 64;
    static constexpr unsigned kMaxFrames = 128;
    static constexpr int kCheckpointStride = 8;

    struct Record {
        std::uint32_t offset;
        std::uint16_t bytes;
        bool delta;
    };

    void close();
    bool read(std::size_t offset, void* destination, std::size_t length) const;
    bool index_track(pet::Mood mood);
    bool decode_record(int record_index);
    bool seek_previous(int target);
    std::uint8_t* checkpoint(int index) const;

    FILE* file_ = nullptr;
    const std::uint8_t* memory_ = nullptr;
    std::size_t length_ = 0;
    std::array<std::uint32_t, pet::MoodCount + 1> offsets_{};
    std::array<std::uint16_t, kPaletteCount> palette_{};
    std::array<Record, kMaxFrames> records_{};
    std::uint8_t* frame_ = nullptr;
    std::uint8_t* scratch_ = nullptr;
    std::uint8_t* checkpoints_ = nullptr;
    std::uint8_t background_ = 0;
    std::uint16_t fps_ = 12;
    std::uint16_t count_ = 0;
    pet::FrameSequence sequence_;
    int index_ = -1;
    int mood_ = -1;
    bool valid_ = false;
    bool completed_cycle_ = false;
};
