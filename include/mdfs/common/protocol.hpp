#pragma once

#include "mdfs/common/buffer.hpp"
#include "mdfs/common/types.hpp"

#include <string>
#include <vector>

namespace mdfs {

struct RpcResult {
  Status status = Status::Ok;
  std::string message;
};

void write_status(BufferWriter& w, Status status, const std::string& message = "");
RpcResult read_status(BufferReader& r);

void write_endpoint(BufferWriter& w, const Endpoint& ep);
Endpoint read_endpoint(BufferReader& r);

void write_stat(BufferWriter& w, const FileStat& st);
FileStat read_stat(BufferReader& r);

void write_dirent(BufferWriter& w, const DirEntry& e);
DirEntry read_dirent(BufferReader& r);

void write_chunk_location(BufferWriter& w, const ChunkLocation& loc);
ChunkLocation read_chunk_location(BufferReader& r);

}  // namespace mdfs
