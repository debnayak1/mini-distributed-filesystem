#include "test_harness.hpp"

#include "mdfs/common/crc32.hpp"
#include "mdfs/common/util.hpp"
#include "mdfs/datanode/chunk_store.hpp"

#include <string>
#include <unistd.h>

TEST(chunk_store_write_read_delete) {
  std::string dir = std::string("/tmp/mdfs-chunk-store-") + std::to_string(getpid());
  mdfs::ensure_dir(dir);
  mdfs::ChunkStore store(dir);
  CHECK(store.init());
  std::string data = "chunk-payload";
  uint32_t sum = mdfs::crc32(data.data(), data.size());
  CHECK_EQ(store.write(42, data, sum), mdfs::Status::Ok);
  std::string out;
  uint32_t got = 0;
  CHECK_EQ(store.read(42, out, got), mdfs::Status::Ok);
  CHECK_EQ(out, data);
  CHECK_EQ(got, sum);
  CHECK(store.exists(42));
  CHECK_EQ(store.remove(42), mdfs::Status::Ok);
  CHECK(!store.exists(42));
}

TEST(chunk_store_rejects_bad_checksum) {
  std::string dir = std::string("/tmp/mdfs-chunk-bad-") + std::to_string(getpid());
  mdfs::ensure_dir(dir);
  mdfs::ChunkStore store(dir);
  CHECK(store.init());
  CHECK_EQ(store.write(1, "abc", 1), mdfs::Status::ChecksumMismatch);
}
