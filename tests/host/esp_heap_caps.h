#pragma once

#include <cstdlib>

inline constexpr unsigned MALLOC_CAP_SPIRAM = 1;
inline constexpr unsigned MALLOC_CAP_8BIT = 2;

inline void* heap_caps_malloc(std::size_t size, unsigned) { return std::malloc(size); }
inline void heap_caps_free(void* memory) { std::free(memory); }
