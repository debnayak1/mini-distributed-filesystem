#pragma once

#include "mdfs/common/config.hpp"
#include "mdfs/common/types.hpp"

#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mdfs {

struct ChunkMeta {
  ChunkId id = 0;
  uint32_t index = 0;
  uint32_t size = 0;
  uint32_t checksum = 0;
  std::vector<NodeId> replicas;
  bool committed = false;
};

struct Inode {
  FileId id = 0;
  std::string path;
  bool is_dir = false;
  uint64_t size = 0;
  uint64_t mtime_ms = 0;
  uint32_t replication = kDefaultReplication;
  std::vector<ChunkMeta> chunks;
};

struct Lease {
  FileId file_id = 0;
  std::string owner;
  OpenMode mode = OpenMode::Read;
  uint64_t expires_ms = 0;
  int readers = 0;
  bool writer = false;
};

class MetadataStore {
 public:
  explicit MetadataStore(MasterConfig cfg);

  bool load();
  bool persist();

  Status mkdir(const std::string& path);
  Status create_file(const std::string& path);
  Status remove(const std::string& path);
  Status list(const std::string& path, std::vector<DirEntry>& out);
  Status stat(const std::string& path, FileStat& out);

  Status register_datanode(NodeId id, const Endpoint& ep, NodeId& assigned);
  Status heartbeat(NodeId id, uint64_t chunk_count, uint64_t free_bytes,
                   const std::vector<ChunkId>& inventory, bool has_inventory);
  std::vector<DataNodeInfo> live_nodes() const;
  std::vector<DataNodeInfo> all_nodes() const;
  void expire_dead_nodes();

  Status open(const std::string& path, OpenMode mode, const std::string& owner,
              FileId& file_id, FileStat& st);
  Status close(FileId file_id, const std::string& owner);
  void expire_leases();

  Status allocate_chunk(FileId file_id, uint32_t index, const std::string& owner,
                        ChunkLocation& loc);
  Status commit_chunk(FileId file_id, ChunkId chunk_id, uint32_t size, uint32_t checksum,
                      const std::vector<NodeId>& replicas, const std::string& owner);
  Status get_layout(const std::string& path, FileStat& st, std::vector<ChunkLocation>& chunks);

  struct ReplicaTask {
    ChunkId chunk_id = 0;
    NodeId source = 0;
    Endpoint source_ep;
    NodeId target = 0;
    Endpoint target_ep;
    uint32_t size = 0;
    uint32_t checksum = 0;
  };
  std::vector<ReplicaTask> plan_rereplication();
  void apply_replica(ChunkId chunk_id, NodeId node);

  uint32_t chunk_size() const { return cfg_.chunk_size; }
  uint32_t replication() const { return cfg_.replication; }

 private:
  Inode* find_unlocked(const std::string& path);
  const Inode* find_unlocked(const std::string& path) const;
  Status ensure_parents_unlocked(const std::string& path);
  std::vector<NodeId> pick_nodes_unlocked(uint32_t n, const std::vector<NodeId>& exclude);
  void fill_location_unlocked(const ChunkMeta& c, ChunkLocation& loc) const;
  bool persist_unlocked();
  std::string serialize_unlocked() const;
  bool deserialize_unlocked(const std::string& data);
  void reap_expired_leases_unlocked();

  MasterConfig cfg_;
  mutable std::mutex mu_;
  std::unordered_map<std::string, Inode> inodes_;
  std::unordered_map<FileId, std::string> id_to_path_;
  std::unordered_map<NodeId, DataNodeInfo> nodes_;
  std::unordered_map<FileId, Lease> leases_;
  FileId next_file_id_ = 1;
  ChunkId next_chunk_id_ = 1;
  NodeId next_node_id_ = 1;
};

}  // namespace mdfs
