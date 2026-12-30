#include "mdfs/common/crc32.hpp"

namespace mdfs {
namespace {

uint32_t table[256];
bool table_ready = false;

void init_table() {
  for (uint32_t i = 0; i < 256; ++i) {
    uint32_t c = i;
    for (int j = 0; j < 8; ++j) {
      c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
    }
    table[i] = c;
  }
  table_ready = true;
}

}  // namespace

uint32_t crc32_update(uint32_t crc, const void* data, size_t len) {
  if (!table_ready) {
    init_table();
  }
  const auto* p = static_cast<const uint8_t*>(data);
  crc = ~crc;
  for (size_t i = 0; i < len; ++i) {
    crc = table[(crc ^ p[i]) & 0xff] ^ (crc >> 8);
  }
  return ~crc;
}

uint32_t crc32(const void* data, size_t len) { return crc32_update(0, data, len); }

}  // namespace mdfs
