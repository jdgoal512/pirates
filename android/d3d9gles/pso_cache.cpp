#include "pso_cache.h"

#include <cstring>

namespace d3d9gles::gl {

uint64_t HashBytes(const void* data, size_t size) {
    uint64_t hash = 1469598103934665603ull;
    const uint8_t* bytes = (const uint8_t*)data;
    for (size_t i = 0; i < size; i++) {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

uint64_t HashWords(const void* data, size_t size) {
    uint64_t hash = 0x9e3779b97f4a7c15ull ^ size;
    const uint8_t* bytes = (const uint8_t*)data;
    size_t i = 0;
    for (; i + 8 <= size; i += 8) {
        uint64_t word;
        memcpy(&word, bytes + i, 8);
        hash = (hash ^ word) * 0xff51afd7ed558ccdull;
        hash ^= hash >> 32;
    }
    if (i < size) {
        uint64_t word = 0;
        memcpy(&word, bytes + i, size - i);
        hash = (hash ^ word) * 0xff51afd7ed558ccdull;
        hash ^= hash >> 32;
    }
    return hash;
}

}  // namespace d3d9gles::gl