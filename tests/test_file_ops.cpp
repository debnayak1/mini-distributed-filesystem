#include "cluster_fixture.hpp"

#include <atomic>
#include <thread>

TEST(multiple_file_operations) {
  Cluster c;
  c.start();
  auto client = c.client();

  CHECK_EQ(client.mkdir("/ops"), mdfs::Status::Ok);
  CHECK_EQ(client.mkdir("/ops/a"), mdfs::Status::Ok);
  CHECK_EQ(client.mkdir("/ops/b"), mdfs::Status::Ok);

  constexpr int kFiles = 12;
  for (int i = 0; i < kFiles; ++i) {
    std::string dir = (i % 2 == 0) ? "/ops/a/" : "/ops/b/";
    std::string path = dir + "f" + std::to_string(i);
    CHECK_EQ(client.put_bytes(path, pattern(3000 + i * 50, static_cast<char>('A' + i))),
             mdfs::Status::Ok);
  }

  std::vector<mdfs::DirEntry> a_entries;
  std::vector<mdfs::DirEntry> b_entries;
  CHECK_EQ(client.list("/ops/a", a_entries), mdfs::Status::Ok);
  CHECK_EQ(client.list("/ops/b", b_entries), mdfs::Status::Ok);
  CHECK_EQ(a_entries.size(), 6u);
  CHECK_EQ(b_entries.size(), 6u);

  for (int i = 0; i < kFiles; ++i) {
    std::string dir = (i % 2 == 0) ? "/ops/a/" : "/ops/b/";
    std::string path = dir + "f" + std::to_string(i);
    mdfs::FileStat st;
    CHECK_EQ(client.stat(path, st), mdfs::Status::Ok);
    CHECK_EQ(st.size, static_cast<uint64_t>(3000 + i * 50));
    std::string got;
    CHECK_EQ(client.get_bytes(path, got), mdfs::Status::Ok);
    CHECK_EQ(got, pattern(3000 + i * 50, static_cast<char>('A' + i)));
  }

  CHECK_EQ(client.put_bytes("/ops/a/f0", "replaced"), mdfs::Status::Ok);
  std::string replaced;
  CHECK_EQ(client.get_bytes("/ops/a/f0", replaced), mdfs::Status::Ok);
  CHECK_EQ(replaced, std::string("replaced"));

  CHECK_EQ(client.write("/ops/b/f1", 0, "ZZ"), mdfs::Status::Ok);
  std::string patched;
  CHECK_EQ(client.read("/ops/b/f1", 0, 2, patched), mdfs::Status::Ok);
  CHECK_EQ(patched, std::string("ZZ"));

  CHECK_EQ(client.remove("/ops/a/f2"), mdfs::Status::Ok);
  mdfs::FileStat missing;
  CHECK_EQ(client.stat("/ops/a/f2", missing), mdfs::Status::NotFound);
  CHECK_EQ(client.list("/ops/a", a_entries), mdfs::Status::Ok);
  CHECK_EQ(a_entries.size(), 5u);
  c.stop();
}

TEST(concurrent_multiple_file_operations) {
  Cluster c;
  c.start();
  auto setup = c.client();
  CHECK_EQ(setup.mkdir("/mix"), mdfs::Status::Ok);
  for (int i = 0; i < 8; ++i) {
    CHECK_EQ(setup.put_bytes("/mix/seed" + std::to_string(i), pattern(2048, 'S')), mdfs::Status::Ok);
  }

  std::atomic<int> ok{0};
  std::vector<std::thread> threads;
  for (int i = 0; i < 8; ++i) {
    threads.emplace_back([&, i] {
      auto client = c.client();
      std::string seed = "/mix/seed" + std::to_string(i);
      std::string created = "/mix/new" + std::to_string(i);
      std::string got;
      if (client.get_bytes(seed, got) != mdfs::Status::Ok) {
        return;
      }
      if (client.put_bytes(created, pattern(1500 + i, 'N')) != mdfs::Status::Ok) {
        return;
      }
      mdfs::FileStat st;
      if (client.stat(created, st) != mdfs::Status::Ok) {
        return;
      }
      std::vector<mdfs::DirEntry> entries;
      if (client.list("/mix", entries) != mdfs::Status::Ok) {
        return;
      }
      if (client.remove(seed) != mdfs::Status::Ok) {
        return;
      }
      ok.fetch_add(1);
    });
  }
  for (auto& t : threads) {
    t.join();
  }
  CHECK_EQ(ok.load(), 8);

  std::vector<mdfs::DirEntry> entries;
  CHECK_EQ(setup.list("/mix", entries), mdfs::Status::Ok);
  CHECK_EQ(entries.size(), 8u);
  c.stop();
}
