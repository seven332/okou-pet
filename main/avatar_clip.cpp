#include "avatar_clip.h"

#include <algorithm>
#include <cstring>
#include <functional>

#include "esp_heap_caps.h"
#include "miniz.h"
#include <LovyanGFX.hpp>

namespace {
std::uint16_t read16(const std::uint8_t* data)
{
    return static_cast<std::uint16_t>(data[0] | (data[1] << 8));
}

std::uint32_t read32(const std::uint8_t* data)
{
    return data[0] | (static_cast<std::uint32_t>(data[1]) << 8) |
           (static_cast<std::uint32_t>(data[2]) << 16) | (static_cast<std::uint32_t>(data[3]) << 24);
}
}

AvatarClip::~AvatarClip()
{
    close();
}

void AvatarClip::close()
{
    if (file_) std::fclose(file_);
    heap_caps_free(frame_);
    heap_caps_free(scratch_);
    heap_caps_free(checkpoints_);
    file_ = nullptr;
    memory_ = nullptr;
    length_ = 0;
    frame_ = scratch_ = checkpoints_ = nullptr;
    valid_ = false;
}

bool AvatarClip::read(std::size_t offset, void* destination, std::size_t length) const
{
    if (offset > length_ || length > length_ - offset) return false;
    if (memory_) {
        std::memcpy(destination, memory_ + offset, length);
        return true;
    }
    return file_ && std::fseek(file_, offset, SEEK_SET) == 0 &&
           std::fread(destination, 1, length, file_) == length;
}

bool AvatarClip::open(FILE* file, const std::uint8_t* memory, std::size_t length)
{
    close();
    mood_ = -1;
    index_ = -1;
    completed_cycle_ = false;
    file_ = file;
    memory_ = memory;
    length_ = length;
    constexpr std::size_t kPaletteOffset = 12 + pet::MoodCount * sizeof(std::uint32_t);
    constexpr std::size_t kHeaderSize = kPaletteOffset + kPaletteCount * sizeof(std::uint16_t);
    std::array<std::uint8_t, kHeaderSize> header;
    if (!read(0, header.data(), header.size()) || std::memcmp(header.data(), "OKA2", 4) != 0 ||
        read16(header.data() + 4) != kEdge || read16(header.data() + 10) != pet::MoodCount) {
        close();
        return false;
    }
    const auto fps = read16(header.data() + 6);
    count_ = read16(header.data() + 8);
    if (!fps || fps > 30 || count_ < 2 || count_ > kMaxFrames) {
        close();
        return false;
    }

    for (int i = 0; i < pet::MoodCount; ++i) offsets_[i] = read32(header.data() + 12 + i * 4);
    offsets_.back() = length;
    if (offsets_.front() != kHeaderSize ||
        std::adjacent_find(offsets_.begin(), offsets_.end(), std::greater_equal<std::uint32_t>{}) != offsets_.end()) {
        close();
        return false;
    }
    for (std::size_t i = 0; i < palette_.size(); ++i) palette_[i] = read16(header.data() + kPaletteOffset + i * 2);
    fps_ = fps;
    constexpr auto kCaps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    frame_ = static_cast<std::uint8_t*>(heap_caps_malloc(kPixels, kCaps));
    scratch_ = static_cast<std::uint8_t*>(heap_caps_malloc(kPixels, kCaps));
    checkpoints_ = static_cast<std::uint8_t*>(heap_caps_malloc((1 + (count_ - 1) / kCheckpointStride) * kPixels, kCaps));
    valid_ = frame_ && scratch_ && checkpoints_;
    if (!valid_) close();
    return valid_;
}

bool AvatarClip::index_track(pet::Mood mood)
{
    std::size_t cursor = offsets_[mood];
    const auto end = offsets_[mood + 1];
    for (unsigned i = 0; i < count_; ++i) {
        std::uint8_t header[4];
        if (end - cursor < sizeof header || !read(cursor, header, sizeof header)) return false;
        cursor += sizeof header;
        const auto descriptor = read32(header);
        constexpr std::uint32_t kDelta = 0x80000000;
        const auto bytes = descriptor & ~kDelta;
        const bool delta = (descriptor & kDelta) != 0;
        if (!bytes || bytes > 4096 || bytes > end - cursor || (delta && i == 0)) return false;
        records_[i] = {static_cast<std::uint32_t>(cursor), static_cast<std::uint16_t>(bytes), delta};
        cursor += bytes;
    }
    return cursor == end;
}

bool AvatarClip::decode_record(int record_index)
{
    const auto record = records_[record_index];
    static std::uint8_t compressed[4096];
    if (!read(record.offset, compressed, record.bytes) ||
        tinfl_decompress_mem_to_mem(scratch_, kPixels, compressed, record.bytes, TINFL_FLAG_PARSE_ZLIB_HEADER) != kPixels) {
        return false;
    }
    if (record.delta) {
        for (int i = 0; i < kPixels; ++i) scratch_[i] ^= frame_[i];
    }
    if (std::any_of(scratch_, scratch_ + kPixels, [](unsigned index) { return index >= kPaletteCount; })) return false;
    std::swap(frame_, scratch_);
    return true;
}

std::uint8_t* AvatarClip::checkpoint(int index) const
{
    return checkpoints_ + (index / kCheckpointStride) * kPixels;
}

bool AvatarClip::seek_previous(int target)
{
    // XOR is reversible when the current frame was stored as a delta.
    if (records_[index_].delta) return decode_record(index_);
    int anchor = target;
    while (anchor % kCheckpointStride && records_[anchor].delta) --anchor;
    if (anchor % kCheckpointStride == 0) {
        std::memcpy(frame_, checkpoint(anchor), kPixels);
    } else if (!decode_record(anchor)) {
        return false;
    }
    // The preceding checkpoint bounds this replay to at most seven records.
    for (int i = anchor + 1; i <= target; ++i) {
        if (!decode_record(i)) return false;
    }
    return true;
}

bool AvatarClip::verify_track(pet::Mood mood)
{
    if (!valid_) return false;
    // Verifying a track reads the same buffers that playback uses.
    mood_ = -1;
    index_ = -1;
    completed_cycle_ = false;
    valid_ = index_track(mood);
    for (int index = 0; valid_ && index < count_; ++index) {
        valid_ = decode_record(index);
    }
    if (!valid_) close();
    return valid_;
}

bool AvatarClip::advance(pet::Mood mood)
{
    if (!valid_) return false;
    if (mood_ != mood) {
        mood_ = mood;
        index_ = -1;
        sequence_ = pet::FrameSequence(count_);
        if (!index_track(mood)) {
            close();
            return false;
        }
    }

    const int next = static_cast<int>(sequence_.next());
    completed_cycle_ = next == 0 && index_ >= 0;
    if (next < index_) {
        valid_ = seek_previous(next);
    } else {
        valid_ = decode_record(next);
        if (valid_ && next % kCheckpointStride == 0) std::memcpy(checkpoint(next), frame_, kPixels);
    }
    if (!valid_) {
        close();
        return false;
    }
    if (next == 0) background_ = frame_[0];
    index_ = next;
    return true;
}

void AvatarClip::draw(lgfx::LGFX_Sprite& canvas, pet::Rect rect, bool dim) const
{
    if (!valid_ || index_ < 0) return;
    // One even-width row fits in internal memory. The scene canvas resides in PSRAM.
    std::array<std::uint16_t, 466> row;
    for (int y = 0; y < rect.height; ++y) {
        const auto offset = (y * kEdge / rect.height) * kEdge;
        for (int x = 0; x < rect.width; ++x) {
            const auto index = frame_[offset + x * kEdge / rect.width];
            const auto color = palette_[index];
            row[x] = !dim ? color : index == background_ ? 0x2185 :
                static_cast<std::uint16_t>((color & 0xf7de) >> 1);
        }
        canvas.pushImage(rect.x, rect.y + y, rect.width, 1, row.data());
    }
}
