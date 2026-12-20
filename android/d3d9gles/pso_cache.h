// Hashes for the in-memory keys of the GL backend (the shader source cache keys on HashBytes of the token stream).
// GLES has no pipeline state objects, so unlike the Metal side's pso_cache this carries only the hashes.
#pragma once

#include <cstddef>
#include <cstdint>

namespace d3d9gles::gl {

uint64_t HashBytes(const void* data, size_t size);
// For the in-memory keys only (never stored: the shader source cache keeps HashBytes): eight bytes a step.
uint64_t HashWords(const void* data, size_t size);

}  // namespace d3d9gles::gl