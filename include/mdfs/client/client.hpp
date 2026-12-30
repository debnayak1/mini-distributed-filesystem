#pragma once

#include "mdfs/common/buffer.hpp"
#include "mdfs/common/config.hpp"
#include "mdfs/common/net.hpp"
#include "mdfs/common/types.hpp"

#include <string>
#include <vector>

namespace mdfs {

class Client {
 public:
  explicit Client(ClientConfig cfg);

  Status mkdir(const std::string& path);
  Status create(const std::string& path);
  Status remove(const std::string& path);
  Status list(const std::string& path, std::vector<DirEntry>& out);
  Status stat(const std::string& path, FileStat& out);
  Status cluster_status(std::string& report);
  Status get_layout(const std::string& path, FileStat& st, std::vector<ChunkLocation>& chunks);

  Status put_bytes(const std::string& remote, const std::string& data);
  Status get_bytes(const std::string& remote, std::string& data);
  Status put_file(const std::string& local, const std::string& remote);
  Status get_file(const std::string& remote, const std::string& local);

  Status read(const std::string& path, uint64_t offset, size_t len, std::string& out);
  Status write(const std::string& path, uint64_t offset, const std::string& data);

 private:
  bool master_call(Opcode op, const std::vector<uint8_t>& payload, Message& resp,
                   BufferReader& reader, Status& status);
  Status read_chunk_with_failover(const ChunkLocation& loc, std::string& data);
  Status write_chunk_replicas(const ChunkLocation& loc, const std::string& data,
                              uint32_t checksum, std::vector<NodeId>& ok_replicas);

  ClientConfig cfg_;
  std::string owner_id_;
};

}  // namespace mdfs
