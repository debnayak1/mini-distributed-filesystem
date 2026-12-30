#include "mdfs/master/metadata.hpp"

#include "mdfs/common/logger.hpp"
#include "mdfs/common/util.hpp"

#include <algorithm>
#include <sstream>

namespace mdfs {

MetadataStore::MetadataStore(MasterConfig cfg) : cfg_(std::move(cfg)) {
  Inode root;
  root.id = next_file_id_++;
  root.path = "/";
  root.is_dir = true;
  root.mtime_ms = now_ms();
  inodes_["/"] = root;
  id_to_path_[root.id] = "/";
}

bool MetadataStore::load() {
  std::lock_guard<std::mutex> lock(mu_);
  std::string path = join_path(cfg_.data_dir, "metadata.db");
  if (!file_exists(path)) {
    return true;
  }
  std::string data;
  if (!read_file(path, data)) {
    log_error("failed to read metadata snapshot");
    return false;
  }
  if (!deserialize_unlocked(data)) {
    log_error("failed to parse metadata snapshot");
    return false;
  }
  log_info("loaded metadata snapshot with " + std::to_string(inodes_.size()) + " inodes");
  return true;
}

bool MetadataStore::persist() {
  std::lock_guard<std::mutex> lock(mu_);
  return persist_unlocked();
}

bool MetadataStore::persist_unlocked() {
  if (!ensure_dir(cfg_.data_dir)) {
    return false;
  }
  return write_file_atomic(join_path(cfg_.data_dir, "metadata.db"), serialize_unlocked());
}

std::string MetadataStore::serialize_unlocked() const {
  std::ostringstream out;
  out << "MDFS_META 1\n";
  out << "NEXT " << next_file_id_ << " " << next_chunk_id_ << " " << next_node_id_ << "\n";
  for (const auto& kv : nodes_) {
    const auto& n = kv.second;
    out << "NODE " << n.id << " " << n.endpoint.host << " " << n.endpoint.port << " "
        << n.chunk_count << " " << n.free_bytes << "\n";
  }
  for (const auto& kv : inodes_) {
    const auto& in = kv.second;
    out << "INODE " << in.id << " " << (in.is_dir ? "D" : "F") << " " << in.size << " "
        << in.mtime_ms << " " << in.replication << " " << in.path << "\n";
    for (const auto& c : in.chunks) {
      out << "CHUNK " << in.id << " " << c.id << " " << c.index << " " << c.size << " "
          << c.checksum << " " << (c.committed ? 1 : 0);
      for (NodeId r : c.replicas) {
        out << " " << r;
      }
      out << "\n";
    }
  }
  out << "END\n";
  return out.str();
}

bool MetadataStore::deserialize_unlocked(const std::string& data) {
  std::istringstream in(data);
  std::string line;
  if (!std::getline(in, line) || !starts_with(line, "MDFS_META")) {
    return false;
  }
  inodes_.clear();
  id_to_path_.clear();
  nodes_.clear();
  while (std::getline(in, line)) {
    if (line.empty()) {
      continue;
    }
    std::istringstream ls(line);
    std::string tag;
    ls >> tag;
    if (tag == "END") {
      break;
    }
    if (tag == "NEXT") {
      ls >> next_file_id_ >> next_chunk_id_ >> next_node_id_;
    } else if (tag == "NODE") {
      DataNodeInfo n;
      ls >> n.id >> n.endpoint.host >> n.endpoint.port >> n.chunk_count >> n.free_bytes;
      n.last_heartbeat_ms = now_ms();
      n.alive = false;
      nodes_[n.id] = n;
    } else if (tag == "INODE") {
      Inode inode;
      std::string kind;
      ls >> inode.id >> kind >> inode.size >> inode.mtime_ms >> inode.replication;
      ls >> std::ws;
      std::getline(ls, inode.path);
      inode.is_dir = (kind == "D");
      inodes_[inode.path] = inode;
      id_to_path_[inode.id] = inode.path;
    } else if (tag == "CHUNK") {
      FileId fid = 0;
      ChunkMeta c;
      int committed = 0;
      ls >> fid >> c.id >> c.index >> c.size >> c.checksum >> committed;
      c.committed = committed != 0;
      NodeId r = 0;
      while (ls >> r) {
        c.replicas.push_back(r);
      }
      auto it = id_to_path_.find(fid);
      if (it == id_to_path_.end()) {
        continue;
      }
      auto& inode = inodes_[it->second];
      if (c.index >= inode.chunks.size()) {
        inode.chunks.resize(c.index + 1);
      }
      inode.chunks[c.index] = c;
    }
  }
  if (inodes_.find("/") == inodes_.end()) {
    Inode root;
    root.id = 1;
    root.path = "/";
    root.is_dir = true;
    root.mtime_ms = now_ms();
    inodes_["/"] = root;
    id_to_path_[root.id] = "/";
  }
  return true;
}

Inode* MetadataStore::find_unlocked(const std::string& path) {
  auto it = inodes_.find(normalize_path(path));
  return it == inodes_.end() ? nullptr : &it->second;
}

const Inode* MetadataStore::find_unlocked(const std::string& path) const {
  auto it = inodes_.find(normalize_path(path));
  return it == inodes_.end() ? nullptr : &it->second;
}

Status MetadataStore::ensure_parents_unlocked(const std::string& path) {
  std::string parent = parent_path(path);
  const Inode* p = find_unlocked(parent);
  if (!p) {
    return Status::NotFound;
  }
  if (!p->is_dir) {
    return Status::InvalidArgument;
  }
  return Status::Ok;
}

Status MetadataStore::mkdir(const std::string& path) {
  std::lock_guard<std::mutex> lock(mu_);
  std::string n = normalize_path(path);
  if (n == "/") {
    return Status::AlreadyExists;
  }
  if (find_unlocked(n)) {
    return Status::AlreadyExists;
  }
  Status st = ensure_parents_unlocked(n);
  if (st != Status::Ok) {
    return st;
  }
  Inode inode;
  inode.id = next_file_id_++;
  inode.path = n;
  inode.is_dir = true;
  inode.mtime_ms = now_ms();
  inodes_[n] = inode;
  id_to_path_[inode.id] = n;
  persist_unlocked();
  return Status::Ok;
}

Status MetadataStore::create_file(const std::string& path) {
  std::lock_guard<std::mutex> lock(mu_);
  std::string n = normalize_path(path);
  if (find_unlocked(n)) {
    return Status::AlreadyExists;
  }
  Status st = ensure_parents_unlocked(n);
  if (st != Status::Ok) {
    return st;
  }
  Inode inode;
  inode.id = next_file_id_++;
  inode.path = n;
  inode.is_dir = false;
  inode.mtime_ms = now_ms();
  inode.replication = cfg_.replication;
  inodes_[n] = inode;
  id_to_path_[inode.id] = n;
  persist_unlocked();
  return Status::Ok;
}

Status MetadataStore::remove(const std::string& path) {
  std::lock_guard<std::mutex> lock(mu_);
  std::string n = normalize_path(path);
  if (n == "/") {
    return Status::PermissionDenied;
  }
  Inode* inode = find_unlocked(n);
  if (!inode) {
    return Status::NotFound;
  }
  if (inode->is_dir) {
    std::string prefix = n + "/";
    for (const auto& kv : inodes_) {
      if (starts_with(kv.first, prefix)) {
        return Status::Conflict;
      }
    }
  }
  FileId id = inode->id;
  leases_.erase(id);
  id_to_path_.erase(id);
  inodes_.erase(n);
  persist_unlocked();
  return Status::Ok;
}

Status MetadataStore::list(const std::string& path, std::vector<DirEntry>& out) {
  std::lock_guard<std::mutex> lock(mu_);
  std::string n = normalize_path(path);
  const Inode* inode = find_unlocked(n);
  if (!inode) {
    return Status::NotFound;
  }
  if (!inode->is_dir) {
    return Status::InvalidArgument;
  }
  out.clear();
  std::string prefix = n == "/" ? "/" : n + "/";
  for (const auto& kv : inodes_) {
    if (kv.first == n) {
      continue;
    }
    if (!starts_with(kv.first, prefix)) {
      continue;
    }
    std::string rest = kv.first.substr(prefix.size());
    if (rest.find('/') != std::string::npos) {
      continue;
    }
    DirEntry e;
    e.name = rest;
    e.is_dir = kv.second.is_dir;
    e.size = kv.second.size;
    out.push_back(e);
  }
  std::sort(out.begin(), out.end(),
            [](const DirEntry& a, const DirEntry& b) { return a.name < b.name; });
  return Status::Ok;
}

Status MetadataStore::stat(const std::string& path, FileStat& out) {
  std::lock_guard<std::mutex> lock(mu_);
  const Inode* inode = find_unlocked(path);
  if (!inode) {
    return Status::NotFound;
  }
  out.path = inode->path;
  out.is_dir = inode->is_dir;
  out.size = inode->size;
  out.mtime_ms = inode->mtime_ms;
  out.chunk_count = static_cast<uint32_t>(inode->chunks.size());
  out.replication = inode->replication;
  return Status::Ok;
}

Status MetadataStore::register_datanode(NodeId id, const Endpoint& ep, NodeId& assigned) {
  std::lock_guard<std::mutex> lock(mu_);
  if (id == 0) {
    for (auto& kv : nodes_) {
      if (kv.second.endpoint.host == ep.host && kv.second.endpoint.port == ep.port) {
        id = kv.first;
        break;
      }
    }
  }
  if (id == 0) {
    id = next_node_id_++;
  } else if (id >= next_node_id_) {
    next_node_id_ = id + 1;
  }
  DataNodeInfo info;
  info.id = id;
  info.endpoint = ep;
  info.last_heartbeat_ms = now_ms();
  info.alive = true;
  auto it = nodes_.find(id);
  if (it != nodes_.end()) {
    info.chunk_count = it->second.chunk_count;
    info.free_bytes = it->second.free_bytes;
  }
  nodes_[id] = info;
  assigned = id;
  persist_unlocked();
  log_info("registered datanode " + std::to_string(id) + " at " + ep.str());
  return Status::Ok;
}

Status MetadataStore::heartbeat(NodeId id, uint64_t chunk_count, uint64_t free_bytes,
                                const std::vector<ChunkId>& inventory, bool has_inventory) {
  std::lock_guard<std::mutex> lock(mu_);
  auto it = nodes_.find(id);
  if (it == nodes_.end()) {
    return Status::NotFound;
  }
  it->second.last_heartbeat_ms = now_ms();
  it->second.alive = true;
  it->second.chunk_count = chunk_count;
  it->second.free_bytes = free_bytes;
  if (has_inventory) {
    std::unordered_map<ChunkId, bool> present;
    for (ChunkId c : inventory) {
      present[c] = true;
    }
    for (auto& kv : inodes_) {
      for (auto& chunk : kv.second.chunks) {
        bool listed = std::find(chunk.replicas.begin(), chunk.replicas.end(), id) !=
                      chunk.replicas.end();
        bool on_disk = present.find(chunk.id) != present.end();
        if (listed && !on_disk) {
          chunk.replicas.erase(std::remove(chunk.replicas.begin(), chunk.replicas.end(), id),
                               chunk.replicas.end());
        }
      }
    }
  }
  return Status::Ok;
}

std::vector<DataNodeInfo> MetadataStore::live_nodes() const {
  std::lock_guard<std::mutex> lock(mu_);
  std::vector<DataNodeInfo> out;
  uint64_t now = now_ms();
  for (const auto& kv : nodes_) {
    if (kv.second.alive && now - kv.second.last_heartbeat_ms <= kHeartbeatTimeoutMs) {
      out.push_back(kv.second);
    }
  }
  return out;
}

std::vector<DataNodeInfo> MetadataStore::all_nodes() const {
  std::lock_guard<std::mutex> lock(mu_);
  std::vector<DataNodeInfo> out;
  for (const auto& kv : nodes_) {
    out.push_back(kv.second);
  }
  return out;
}

void MetadataStore::expire_dead_nodes() {
  std::lock_guard<std::mutex> lock(mu_);
  uint64_t now = now_ms();
  for (auto& kv : nodes_) {
    if (kv.second.alive && now - kv.second.last_heartbeat_ms > kHeartbeatTimeoutMs) {
      kv.second.alive = false;
      log_warn("datanode " + std::to_string(kv.first) + " timed out");
    }
  }
}

void MetadataStore::reap_expired_leases_unlocked() {
  uint64_t now = now_ms();
  for (auto it = leases_.begin(); it != leases_.end();) {
    if (it->second.expires_ms < now) {
      it = leases_.erase(it);
    } else {
      ++it;
    }
  }
}

Status MetadataStore::open(const std::string& path, OpenMode mode, const std::string& owner,
                           FileId& file_id, FileStat& st) {
  std::lock_guard<std::mutex> lock(mu_);
  reap_expired_leases_unlocked();
  std::string n = normalize_path(path);
  Inode* inode = find_unlocked(n);
  if (!inode) {
    if (mode == OpenMode::Read) {
      return Status::NotFound;
    }
    Status pst = ensure_parents_unlocked(n);
    if (pst != Status::Ok) {
      return pst;
    }
    Inode created;
    created.id = next_file_id_++;
    created.path = n;
    created.is_dir = false;
    created.mtime_ms = now_ms();
    created.replication = cfg_.replication;
    inodes_[n] = created;
    id_to_path_[created.id] = n;
    inode = &inodes_[n];
    persist_unlocked();
  }
  if (inode->is_dir) {
    return Status::InvalidArgument;
  }
  Lease& lease = leases_[inode->id];
  bool want_write = mode == OpenMode::Write || mode == OpenMode::ReadWrite;
  if (want_write) {
    if ((lease.writer && lease.owner != owner) || lease.readers > 0) {
      return Status::Conflict;
    }
    lease.writer = true;
    lease.owner = owner;
  } else {
    if (lease.writer && lease.owner != owner) {
      return Status::Conflict;
    }
    lease.readers += 1;
    if (lease.owner.empty()) {
      lease.owner = owner;
    }
  }
  lease.file_id = inode->id;
  lease.mode = mode;
  lease.expires_ms = now_ms() + kLeaseTimeoutMs;
  file_id = inode->id;
  st.path = inode->path;
  st.is_dir = false;
  st.size = inode->size;
  st.mtime_ms = inode->mtime_ms;
  st.chunk_count = static_cast<uint32_t>(inode->chunks.size());
  st.replication = inode->replication;
  return Status::Ok;
}

Status MetadataStore::close(FileId file_id, const std::string& owner) {
  std::lock_guard<std::mutex> lock(mu_);
  auto it = leases_.find(file_id);
  if (it == leases_.end()) {
    return Status::Ok;
  }
  Lease& lease = it->second;
  if (lease.writer) {
    if (!owner.empty() && lease.owner != owner) {
      return Status::PermissionDenied;
    }
    leases_.erase(it);
    return Status::Ok;
  }
  if (lease.readers > 0) {
    lease.readers -= 1;
  }
  if (lease.readers <= 0 && !lease.writer) {
    leases_.erase(it);
  }
  return Status::Ok;
}

void MetadataStore::expire_leases() {
  std::lock_guard<std::mutex> lock(mu_);
  reap_expired_leases_unlocked();
}

std::vector<NodeId> MetadataStore::pick_nodes_unlocked(uint32_t n,
                                                       const std::vector<NodeId>& exclude) {
  std::vector<DataNodeInfo> live;
  uint64_t now = now_ms();
  for (const auto& kv : nodes_) {
    if (!kv.second.alive || now - kv.second.last_heartbeat_ms > kHeartbeatTimeoutMs) {
      continue;
    }
    if (std::find(exclude.begin(), exclude.end(), kv.first) != exclude.end()) {
      continue;
    }
    live.push_back(kv.second);
  }
  std::sort(live.begin(), live.end(), [](const DataNodeInfo& a, const DataNodeInfo& b) {
    if (a.chunk_count != b.chunk_count) {
      return a.chunk_count < b.chunk_count;
    }
    return a.id < b.id;
  });
  std::vector<NodeId> out;
  for (const auto& node : live) {
    out.push_back(node.id);
    if (out.size() >= n) {
      break;
    }
  }
  return out;
}

void MetadataStore::fill_location_unlocked(const ChunkMeta& c, ChunkLocation& loc) const {
  loc.chunk_id = c.id;
  loc.index = c.index;
  loc.size = c.size;
  loc.checksum = c.checksum;
  loc.replicas.clear();
  loc.endpoints.clear();
  uint64_t now = now_ms();
  for (NodeId id : c.replicas) {
    auto it = nodes_.find(id);
    if (it == nodes_.end()) {
      continue;
    }
    if (!it->second.alive || now - it->second.last_heartbeat_ms > kHeartbeatTimeoutMs) {
      continue;
    }
    loc.replicas.push_back(id);
    loc.endpoints.push_back(it->second.endpoint);
  }
}

Status MetadataStore::allocate_chunk(FileId file_id, uint32_t index, const std::string& owner,
                                     ChunkLocation& loc) {
  std::lock_guard<std::mutex> lock(mu_);
  reap_expired_leases_unlocked();
  auto pit = id_to_path_.find(file_id);
  if (pit == id_to_path_.end()) {
    return Status::NotFound;
  }
  auto lit = leases_.find(file_id);
  if (lit == leases_.end() || !lit->second.writer || lit->second.owner != owner) {
    return Status::PermissionDenied;
  }
  lit->second.expires_ms = now_ms() + kLeaseTimeoutMs;
  Inode& inode = inodes_[pit->second];
  if (index > inode.chunks.size()) {
    return Status::InvalidArgument;
  }
  if (index == inode.chunks.size()) {
    inode.chunks.push_back(ChunkMeta{});
  }
  ChunkMeta& chunk = inode.chunks[index];
  if (chunk.id == 0) {
    chunk.id = next_chunk_id_++;
    chunk.index = index;
  }
  uint32_t live_count = 0;
  uint64_t now = now_ms();
  for (const auto& kv : nodes_) {
    if (kv.second.alive && now - kv.second.last_heartbeat_ms <= kHeartbeatTimeoutMs) {
      ++live_count;
    }
  }
  if (live_count == 0) {
    return Status::Unavailable;
  }
  uint32_t want = std::min(inode.replication, live_count);
  auto picked = pick_nodes_unlocked(want, {});
  if (picked.empty()) {
    return Status::Unavailable;
  }
  chunk.replicas = picked;
  chunk.committed = false;
  fill_location_unlocked(chunk, loc);
  persist_unlocked();
  return Status::Ok;
}

Status MetadataStore::commit_chunk(FileId file_id, ChunkId chunk_id, uint32_t size,
                                   uint32_t checksum, const std::vector<NodeId>& replicas,
                                   const std::string& owner) {
  std::lock_guard<std::mutex> lock(mu_);
  auto pit = id_to_path_.find(file_id);
  if (pit == id_to_path_.end()) {
    return Status::NotFound;
  }
  auto lit = leases_.find(file_id);
  if (lit == leases_.end() || !lit->second.writer || lit->second.owner != owner) {
    return Status::PermissionDenied;
  }
  lit->second.expires_ms = now_ms() + kLeaseTimeoutMs;
  Inode& inode = inodes_[pit->second];
  ChunkMeta* found = nullptr;
  for (auto& c : inode.chunks) {
    if (c.id == chunk_id) {
      found = &c;
      break;
    }
  }
  if (!found) {
    return Status::NotFound;
  }
  if (replicas.empty()) {
    return Status::Unavailable;
  }
  found->size = size;
  found->checksum = checksum;
  found->replicas = replicas;
  found->committed = true;
  uint64_t new_size = 0;
  for (const auto& c : inode.chunks) {
    if (c.committed) {
      new_size += c.size;
    }
  }
  inode.size = new_size;
  inode.mtime_ms = now_ms();
  persist_unlocked();
  return Status::Ok;
}

Status MetadataStore::get_layout(const std::string& path, FileStat& st,
                                 std::vector<ChunkLocation>& chunks) {
  std::lock_guard<std::mutex> lock(mu_);
  const Inode* inode = find_unlocked(path);
  if (!inode) {
    return Status::NotFound;
  }
  if (inode->is_dir) {
    return Status::InvalidArgument;
  }
  st.path = inode->path;
  st.is_dir = false;
  st.size = inode->size;
  st.mtime_ms = inode->mtime_ms;
  st.chunk_count = static_cast<uint32_t>(inode->chunks.size());
  st.replication = inode->replication;
  chunks.clear();
  for (const auto& c : inode->chunks) {
    if (!c.committed) {
      continue;
    }
    ChunkLocation loc;
    fill_location_unlocked(c, loc);
    chunks.push_back(loc);
  }
  return Status::Ok;
}

std::vector<MetadataStore::ReplicaTask> MetadataStore::plan_rereplication() {
  std::lock_guard<std::mutex> lock(mu_);
  std::vector<ReplicaTask> tasks;
  uint64_t now = now_ms();
  auto is_live = [&](NodeId id) {
    auto it = nodes_.find(id);
    return it != nodes_.end() && it->second.alive &&
           now - it->second.last_heartbeat_ms <= kHeartbeatTimeoutMs;
  };
  for (auto& kv : inodes_) {
    Inode& inode = kv.second;
    if (inode.is_dir) {
      continue;
    }
    for (auto& chunk : inode.chunks) {
      if (!chunk.committed) {
        continue;
      }
      std::vector<NodeId> live_replicas;
      for (NodeId id : chunk.replicas) {
        if (is_live(id)) {
          live_replicas.push_back(id);
        }
      }
      chunk.replicas = live_replicas;
      if (live_replicas.empty()) {
        continue;
      }
      uint32_t want = std::min(inode.replication, static_cast<uint32_t>([&] {
                                 uint32_t c = 0;
                                 for (const auto& n : nodes_) {
                                   if (is_live(n.first)) {
                                     ++c;
                                   }
                                 }
                                 return c;
                               }()));
      if (live_replicas.size() >= want) {
        continue;
      }
      auto targets = pick_nodes_unlocked(want - static_cast<uint32_t>(live_replicas.size()),
                                         live_replicas);
      NodeId source = live_replicas.front();
      for (NodeId target : targets) {
        ReplicaTask t;
        t.chunk_id = chunk.id;
        t.source = source;
        t.source_ep = nodes_[source].endpoint;
        t.target = target;
        t.target_ep = nodes_[target].endpoint;
        t.size = chunk.size;
        t.checksum = chunk.checksum;
        tasks.push_back(t);
      }
    }
  }
  return tasks;
}

void MetadataStore::apply_replica(ChunkId chunk_id, NodeId node) {
  std::lock_guard<std::mutex> lock(mu_);
  for (auto& kv : inodes_) {
    for (auto& chunk : kv.second.chunks) {
      if (chunk.id != chunk_id) {
        continue;
      }
      if (std::find(chunk.replicas.begin(), chunk.replicas.end(), node) == chunk.replicas.end()) {
        chunk.replicas.push_back(node);
        persist_unlocked();
      }
      return;
    }
  }
}

}  // namespace mdfs
