#pragma once

#include "mdfs/common/types.hpp"

#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace mdfs {

struct StoredChunk {
  ChunkId id = 0;
  uint32_t size = 0;
  uint32_t checksum = 0;
};

class ChunkStore {
 public:
  explicit ChunkStore(std::string data_dir);

  bool init();
  Status write(ChunkId id, const std::string& data, uint32_t checksum);
  Status read(ChunkId id, std::string& data, uint32_t& checksum);
  Status remove(ChunkId id);
  bool exists(ChunkId id) const;
  std::vector<ChunkId> list() const;
  uint64_t chunk_count() const;
  uint64_t free_bytes() const;
  std::string path_for(ChunkId id) const;

 private:
  bool load_index();
  bool persist_index_unlocked();

  std::string data_dir_;
  std::string chunk_dir_;
  mutable std::mutex mu_;
  std::unordered_map<ChunkId, StoredChunk> index_;
};

}  // namespace mdfs
