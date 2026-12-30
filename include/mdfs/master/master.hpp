#pragma once

#include "mdfs/common/config.hpp"
#include "mdfs/common/net.hpp"
#include "mdfs/master/metadata.hpp"

#include <atomic>
#include <memory>
#include <thread>

namespace mdfs {

class MasterServer {
 public:
  explicit MasterServer(MasterConfig cfg);
  ~MasterServer();

  bool start();
  void stop();
  uint16_t port() const { return server_.port(); }
  MetadataStore& metadata() { return meta_; }

 private:
  void handle_client(int fd);
  void background_loop();
  void handle_rereplication();

  std::vector<uint8_t> handle_rpc(Opcode op, const std::vector<uint8_t>& payload);

  MasterConfig cfg_;
  MetadataStore meta_;
  TcpServer server_;
  std::atomic<bool> running_{false};
  std::thread bg_thread_;
};

}  // namespace mdfs
