#pragma once

#include <cstddef>
#include <zlib.h>

inline constexpr unsigned TINFL_FLAG_PARSE_ZLIB_HEADER = 1;

inline std::size_t tinfl_decompress_mem_to_mem(void* destination, std::size_t capacity,
                                              const void* source, std::size_t size, unsigned)
{
    auto length = static_cast<uLongf>(capacity);
    const auto result = uncompress(static_cast<Bytef*>(destination), &length, static_cast<const Bytef*>(source), size);
    return result == Z_OK ? length : 0;
}
