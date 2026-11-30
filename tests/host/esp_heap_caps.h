#pragma once

#include <cstdlib>

inline constexpr unsigned MALLOC_CAP_SPIRAM = 1;
inline constexpr unsigned MALLOC_CAP_8BIT = 2;

namespace host_heap {
inline int allocations_before_failure = -1;
inline unsigned live_allocations = 0;
}

inline void* heap_caps_malloc(std::size_t size, unsigned)
{
    if (host_heap::allocations_before_failure == 0) return nullptr;
    if (host_heap::allocations_before_failure > 0) --host_heap::allocations_before_failure;
    auto* memory = std::malloc(size);
    if (memory) ++host_heap::live_allocations;
    return memory;
}

inline void heap_caps_free(void* memory)
{
    if (memory) --host_heap::live_allocations;
    std::free(memory);
}
