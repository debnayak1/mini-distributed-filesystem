#pragma once

#include <cstddef>
#include <cstdint>

namespace mdfs {

uint32_t crc32(const void* data, size_t len);
uint32_t crc32_update(uint32_t crc, const void* data, size_t len);

}  // namespace mdfs
