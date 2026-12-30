#include "mdfs/datanode/chunk_store.hpp"

#include "mdfs/common/crc32.hpp"
#include "mdfs/common/logger.hpp"
#include "mdfs/common/util.hpp"

#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include <sys/statvfs.h>
#include <unistd.h>

namespace mdfs {

ChunkStore::ChunkStore(std::string data_dir) : data_dir_(std::move(data_dir)) {
  chunk_dir_ = join_path(data_dir_, "chunks");
}

bool ChunkStore::init() {
  if (!ensure_dir(chunk_dir_)) {
    log_error("cannot create chunk dir " + chunk_dir_);
    return false;
  }
  return load_index();
}

std::string ChunkStore::path_for(ChunkId id) const {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(id));
  std::string hex(buf);
  return join_path(join_path(chunk_dir_, hex.substr(0, 2)), hex);
}

bool ChunkStore::load_index() {
  std::lock_guard<std::mutex> lock(mu_);
  index_.clear();
  std::string idx = join_path(data_dir_, "index.db");
  std::string data;
  if (file_exists(idx) && read_file(idx, data)) {
    std::istringstream in(data);
    ChunkId id = 0;
    uint32_t size = 0;
    uint32_t checksum = 0;
    while (in >> id >> size >> checksum) {
      StoredChunk c{id, size, checksum};
      index_[id] = c;
    }
    return true;
  }
  DIR* dir = opendir(chunk_dir_.c_str());
  if (!dir) {
    return true;
  }
  closedir(dir);
  return persist_index_unlocked();
}

bool ChunkStore::persist_index_unlocked() {
  std::ostringstream out;
  for (const auto& kv : index_) {
    out << kv.second.id << " " << kv.second.size << " " << kv.second.checksum << "\n";
  }
  return write_file_atomic(join_path(data_dir_, "index.db"), out.str());
}

Status ChunkStore::write(ChunkId id, const std::string& data, uint32_t checksum) {
  uint32_t actual = crc32(data.data(), data.size());
  if (checksum != 0 && actual != checksum) {
    return Status::ChecksumMismatch;
  }
  std::string path = path_for(id);
  std::string parent = path.substr(0, path.find_last_of('/'));
  if (!ensure_dir(parent)) {
    return Status::IoError;
  }
  if (!write_file_atomic(path, data)) {
    return Status::IoError;
  }
  std::lock_guard<std::mutex> lock(mu_);
  index_[id] = StoredChunk{id, static_cast<uint32_t>(data.size()), actual};
  persist_index_unlocked();
  return Status::Ok;
}

Status ChunkStore::read(ChunkId id, std::string& data, uint32_t& checksum) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (index_.find(id) == index_.end() && !file_exists(path_for(id))) {
      return Status::NotFound;
    }
  }
  if (!read_file(path_for(id), data)) {
    return Status::NotFound;
  }
  checksum = crc32(data.data(), data.size());
  std::lock_guard<std::mutex> lock(mu_);
  auto it = index_.find(id);
  if (it != index_.end() && it->second.checksum != 0 && it->second.checksum != checksum) {
    return Status::ChecksumMismatch;
  }
  return Status::Ok;
}

Status ChunkStore::remove(ChunkId id) {
  std::string path = path_for(id);
  unlink(path.c_str());
  std::lock_guard<std::mutex> lock(mu_);
  index_.erase(id);
  persist_index_unlocked();
  return Status::Ok;
}

bool ChunkStore::exists(ChunkId id) const {
  std::lock_guard<std::mutex> lock(mu_);
  return index_.find(id) != index_.end();
}

std::vector<ChunkId> ChunkStore::list() const {
  std::lock_guard<std::mutex> lock(mu_);
  std::vector<ChunkId> out;
  out.reserve(index_.size());
  for (const auto& kv : index_) {
    out.push_back(kv.first);
  }
  return out;
}

uint64_t ChunkStore::chunk_count() const {
  std::lock_guard<std::mutex> lock(mu_);
  return index_.size();
}

uint64_t ChunkStore::free_bytes() const {
  struct statvfs st {};
  if (statvfs(data_dir_.c_str(), &st) != 0) {
    return 0;
  }
  return static_cast<uint64_t>(st.f_bavail) * static_cast<uint64_t>(st.f_frsize);
}

}  // namespace mdfs
