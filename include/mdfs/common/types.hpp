#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mdfs {

using ChunkId = uint64_t;
using NodeId = uint32_t;
using FileId = uint64_t;
using RequestId = uint64_t;

constexpr uint32_t kMagic = 0x4D444653;  // "MDFS"
constexpr uint8_t kProtocolVersion = 1;
constexpr uint32_t kDefaultChunkSize = 1024 * 1024;  // 1 MiB
constexpr uint32_t kDefaultReplication = 3;
constexpr uint32_t kMaxPayloadBytes = 16 * 1024 * 1024;
constexpr uint16_t kDefaultMasterPort = 9000;
constexpr uint16_t kDefaultDataNodePort = 9100;
constexpr int kHeartbeatIntervalMs = 2000;
constexpr int kHeartbeatTimeoutMs = 8000;
constexpr int kLeaseTimeoutMs = 30000;
constexpr int kRpcTimeoutMs = 10000;
constexpr int kReReplicationIntervalMs = 3000;

enum class Status : uint16_t {
  Ok = 0,
  NotFound = 1,
  AlreadyExists = 2,
  InvalidArgument = 3,
  IoError = 4,
  Unavailable = 5,
  PermissionDenied = 6,
  Timeout = 7,
  Conflict = 8,
  ChecksumMismatch = 9,
  NoSpace = 10,
  Internal = 11,
};

inline const char* status_name(Status s) {
  switch (s) {
    case Status::Ok:
      return "Ok";
    case Status::NotFound:
      return "NotFound";
    case Status::AlreadyExists:
      return "AlreadyExists";
    case Status::InvalidArgument:
      return "InvalidArgument";
    case Status::IoError:
      return "IoError";
    case Status::Unavailable:
      return "Unavailable";
    case Status::PermissionDenied:
      return "PermissionDenied";
    case Status::Timeout:
      return "Timeout";
    case Status::Conflict:
      return "Conflict";
    case Status::ChecksumMismatch:
      return "ChecksumMismatch";
    case Status::NoSpace:
      return "NoSpace";
    case Status::Internal:
      return "Internal";
  }
  return "Unknown";
}

enum class Opcode : uint8_t {
  // Master RPCs
  RegisterDataNode = 1,
  Heartbeat = 2,
  CreateFile = 3,
  Mkdir = 4,
  Delete = 5,
  List = 6,
  Stat = 7,
  Open = 8,
  Close = 9,
  AllocateChunk = 10,
  CommitChunk = 11,
  GetFileLayout = 12,
  ClusterStatus = 13,

  // DataNode RPCs
  WriteChunk = 20,
  ReadChunk = 21,
  DeleteChunk = 22,
  CopyChunk = 23,
  Ping = 24,
  ListChunks = 25,
};

enum class OpenMode : uint8_t {
  Read = 1,
  Write = 2,
  ReadWrite = 3,
};

struct Endpoint {
  std::string host;
  uint16_t port = 0;

  std::string str() const { return host + ":" + std::to_string(port); }
};

struct DataNodeInfo {
  NodeId id = 0;
  Endpoint endpoint;
  uint64_t last_heartbeat_ms = 0;
  uint64_t chunk_count = 0;
  uint64_t free_bytes = 0;
  bool alive = true;
};

struct ChunkLocation {
  ChunkId chunk_id = 0;
  uint32_t index = 0;
  uint32_t size = 0;
  uint32_t checksum = 0;
  std::vector<NodeId> replicas;
  std::vector<Endpoint> endpoints;
};

struct FileStat {
  std::string path;
  bool is_dir = false;
  uint64_t size = 0;
  uint64_t mtime_ms = 0;
  uint32_t chunk_count = 0;
  uint32_t replication = 0;
};

struct DirEntry {
  std::string name;
  bool is_dir = false;
  uint64_t size = 0;
};

}  // namespace mdfs
