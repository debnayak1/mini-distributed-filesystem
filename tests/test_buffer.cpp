#include "test_harness.hpp"

#include "mdfs/common/buffer.hpp"

TEST(buffer_roundtrip) {
  mdfs::BufferWriter w;
  w.u8(7);
  w.u16(0xBEEF);
  w.u32(0x12345678);
  w.u64(0x1122334455667788ULL);
  w.boolean(true);
  w.str("mdfs");
  mdfs::BufferReader r(w.data());
  CHECK_EQ(r.u8(), 7);
  CHECK_EQ(r.u16(), 0xBEEF);
  CHECK_EQ(r.u32(), 0x12345678u);
  CHECK_EQ(r.u64(), 0x1122334455667788ULL);
  CHECK_EQ(r.boolean(), true);
  CHECK_EQ(r.str(), std::string("mdfs"));
  CHECK(r.empty());
}
