#pragma once

#include "mdfs/common/config.hpp"
#include "mdfs/common/net.hpp"
#include "mdfs/datanode/chunk_store.hpp"

#include <atomic>
#include <thread>

namespace mdfs {

class DataNodeServer {
 public:
  explicit DataNodeServer(DataNodeConfig cfg);
  ~DataNodeServer();

  bool start();
  void stop();
  uint16_t port() const { return server_.port(); }
  NodeId id() const { return node_id_; }

 private:
  void handle_client(int fd);
  void heartbeat_loop();
  bool register_with_master();
  std::vector<uint8_t> handle_rpc(Opcode op, const std::vector<uint8_t>& payload);
  Status copy_from_peer(ChunkId id, const Endpoint& source, uint32_t expected_checksum);

  DataNodeConfig cfg_;
  NodeId node_id_ = 0;
  ChunkStore store_;
  TcpServer server_;
  std::atomic<bool> running_{false};
  std::thread hb_thread_;
};

}  // namespace mdfs
