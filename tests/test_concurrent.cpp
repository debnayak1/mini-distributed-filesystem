#include "cluster_fixture.hpp"

#include <atomic>
#include <thread>

TEST(concurrent_client_connections) {
  Cluster c;
  c.start();
  auto setup = c.client();
  CHECK_EQ(setup.mkdir("/conn"), mdfs::Status::Ok);

  constexpr int kClients = 24;
  std::atomic<int> ok{0};
  std::vector<std::thread> threads;
  for (int i = 0; i < kClients; ++i) {
    threads.emplace_back([&, i] {
      auto client = c.client();
      std::string path = "/conn/client" + std::to_string(i);
      std::string payload = pattern(4096 + i, static_cast<char>('a' + (i % 20)));
      if (client.put_bytes(path, payload) != mdfs::Status::Ok) {
        return;
      }
      std::string report;
      if (client.cluster_status(report) != mdfs::Status::Ok) {
        return;
      }
      mdfs::FileStat st;
      if (client.stat(path, st) != mdfs::Status::Ok || st.size != payload.size()) {
        return;
      }
      std::string got;
      if (client.get_bytes(path, got) == mdfs::Status::Ok && got == payload) {
        ok.fetch_add(1);
      }
    });
  }
  for (auto& t : threads) {
    t.join();
  }
  CHECK_EQ(ok.load(), kClients);

  std::vector<mdfs::DirEntry> entries;
  CHECK_EQ(setup.list("/conn", entries), mdfs::Status::Ok);
  CHECK_EQ(entries.size(), static_cast<size_t>(kClients));
  c.stop();
}

TEST(concurrent_readers_of_same_file) {
  Cluster c;
  c.start();
  auto setup = c.client();
  std::string payload = pattern(70000, 'R');
  CHECK_EQ(setup.put_bytes("/shared.bin", payload), mdfs::Status::Ok);

  constexpr int kReaders = 16;
  std::atomic<int> ok{0};
  std::vector<std::thread> threads;
  for (int i = 0; i < kReaders; ++i) {
    threads.emplace_back([&] {
      auto client = c.client();
      std::string got;
      if (client.get_bytes("/shared.bin", got) == mdfs::Status::Ok && got == payload) {
        ok.fetch_add(1);
      }
    });
  }
  for (auto& t : threads) {
    t.join();
  }
  CHECK_EQ(ok.load(), kReaders);
  c.stop();
}
