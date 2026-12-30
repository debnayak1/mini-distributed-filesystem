#pragma once

#include "mdfs/common/types.hpp"

#include <string>

namespace mdfs {

struct MasterConfig {
  std::string bind_host = "0.0.0.0";
  uint16_t port = kDefaultMasterPort;
  std::string data_dir = "./data/master";
  uint32_t chunk_size = kDefaultChunkSize;
  uint32_t replication = kDefaultReplication;
  int worker_threads = 8;
};

struct DataNodeConfig {
  std::string bind_host = "0.0.0.0";
  std::string advertise_host = "127.0.0.1";
  uint16_t port = kDefaultDataNodePort;
  std::string master_host = "127.0.0.1";
  uint16_t master_port = kDefaultMasterPort;
  std::string data_dir = "./data/datanode";
  NodeId node_id = 0;  // 0 means assign from port
  int worker_threads = 8;
};

struct ClientConfig {
  std::string master_host = "127.0.0.1";
  uint16_t master_port = kDefaultMasterPort;
  int timeout_ms = kRpcTimeoutMs;
};

}  // namespace mdfs
