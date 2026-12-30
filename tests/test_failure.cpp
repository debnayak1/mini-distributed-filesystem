#include "cluster_fixture.hpp"

TEST(node_failure_simulation_read_and_write) {
  Cluster c;
  c.start(3, 3);
  auto client = c.client();
  std::string payload = pattern(80000, 'B');
  CHECK_EQ(client.put_bytes("/ha.bin", payload), mdfs::Status::Ok);

  mdfs::FileStat st;
  std::vector<mdfs::ChunkLocation> chunks;
  CHECK_EQ(client.get_layout("/ha.bin", st, chunks), mdfs::Status::Ok);
  CHECK(!chunks.empty());
  CHECK(min_replicas(chunks) >= 2);
  uint32_t victim = chunks.front().replicas.front();
  c.kill_node_id(victim);

  std::string got;
  CHECK_EQ(client.get_bytes("/ha.bin", got), mdfs::Status::Ok);
  CHECK_EQ(got, payload);

  std::string after = pattern(12000, 'W');
  CHECK_EQ(client.put_bytes("/after-failure.bin", after), mdfs::Status::Ok);
  CHECK_EQ(client.get_bytes("/after-failure.bin", got), mdfs::Status::Ok);
  CHECK_EQ(got, after);

  CHECK(c.wait_dead(1, 12000));
  std::string report;
  CHECK_EQ(client.cluster_status(report), mdfs::Status::Ok);
  CHECK(count_token(report, "DEAD") >= 1);
  CHECK_EQ(client.get_bytes("/ha.bin", got), mdfs::Status::Ok);
  CHECK_EQ(got, payload);
  c.stop();
}

TEST(replication_and_recovery) {
  Cluster c;
  c.start(4, 3);
  auto client = c.client();
  std::string payload = pattern(90000, 'P');
  CHECK_EQ(client.put_bytes("/repl.bin", payload), mdfs::Status::Ok);

  mdfs::FileStat st;
  std::vector<mdfs::ChunkLocation> chunks;
  CHECK_EQ(client.get_layout("/repl.bin", st, chunks), mdfs::Status::Ok);
  CHECK(!chunks.empty());
  CHECK_EQ(min_replicas(chunks), 3u);

  uint32_t victim = chunks.front().replicas.front();
  c.kill_node_id(victim);
  CHECK(c.wait_dead(1, 12000));

  bool restored = false;
  for (int i = 0; i < 40; ++i) {
    chunks.clear();
    if (client.get_layout("/repl.bin", st, chunks) == mdfs::Status::Ok &&
        min_replicas(chunks) >= 3) {
      restored = true;
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
  }
  CHECK(restored);

  std::string got;
  CHECK_EQ(client.get_bytes("/repl.bin", got), mdfs::Status::Ok);
  CHECK_EQ(got, payload);

  uint32_t spare = c.add_datanode();
  (void)spare;
  c.wait_alive(4);
  CHECK_EQ(client.get_bytes("/repl.bin", got), mdfs::Status::Ok);
  CHECK_EQ(got, payload);
  c.stop();
}
