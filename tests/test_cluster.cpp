#include "cluster_fixture.hpp"

#include <atomic>
#include <thread>

TEST(cluster_put_get_and_metadata) {
  Cluster c;
  c.start();
  auto client = c.client();
  CHECK_EQ(client.mkdir("/docs"), mdfs::Status::Ok);
  std::string payload = pattern(150000, 'A');
  CHECK_EQ(client.put_bytes("/docs/readme.txt", payload), mdfs::Status::Ok);
  std::string got;
  CHECK_EQ(client.get_bytes("/docs/readme.txt", got), mdfs::Status::Ok);
  CHECK_EQ(got, payload);
  mdfs::FileStat st;
  CHECK_EQ(client.stat("/docs/readme.txt", st), mdfs::Status::Ok);
  CHECK_EQ(st.size, payload.size());
  CHECK(st.chunk_count >= 2);
  std::vector<mdfs::DirEntry> entries;
  CHECK_EQ(client.list("/docs", entries), mdfs::Status::Ok);
  CHECK_EQ(entries.size(), 1u);
  CHECK_EQ(entries[0].name, std::string("readme.txt"));
  CHECK_EQ(client.remove("/docs/readme.txt"), mdfs::Status::Ok);
  CHECK_EQ(client.stat("/docs/readme.txt", st), mdfs::Status::NotFound);
  c.stop();
}

TEST(cluster_overwrite_and_ranged_read) {
  Cluster c;
  c.start();
  auto client = c.client();
  CHECK_EQ(client.put_bytes("/note", "hello"), mdfs::Status::Ok);
  CHECK_EQ(client.put_bytes("/note", "hello world"), mdfs::Status::Ok);
  std::string slice;
  CHECK_EQ(client.read("/note", 6, 5, slice), mdfs::Status::Ok);
  CHECK_EQ(slice, std::string("world"));
  CHECK_EQ(client.write("/note", 6, "MDFS!"), mdfs::Status::Ok);
  std::string got;
  CHECK_EQ(client.get_bytes("/note", got), mdfs::Status::Ok);
  CHECK_EQ(got, std::string("hello MDFS!"));
  c.stop();
}
