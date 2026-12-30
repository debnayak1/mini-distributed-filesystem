#include "mdfs/common/protocol.hpp"

namespace mdfs {

void write_status(BufferWriter& w, Status status, const std::string& message) {
  w.u16(static_cast<uint16_t>(status));
  w.str(message);
}

RpcResult read_status(BufferReader& r) {
  RpcResult res;
  res.status = static_cast<Status>(r.u16());
  res.message = r.str();
  return res;
}

void write_endpoint(BufferWriter& w, const Endpoint& ep) {
  w.str(ep.host);
  w.u16(ep.port);
}

Endpoint read_endpoint(BufferReader& r) {
  Endpoint ep;
  ep.host = r.str();
  ep.port = r.u16();
  return ep;
}

void write_stat(BufferWriter& w, const FileStat& st) {
  w.str(st.path);
  w.boolean(st.is_dir);
  w.u64(st.size);
  w.u64(st.mtime_ms);
  w.u32(st.chunk_count);
  w.u32(st.replication);
}

FileStat read_stat(BufferReader& r) {
  FileStat st;
  st.path = r.str();
  st.is_dir = r.boolean();
  st.size = r.u64();
  st.mtime_ms = r.u64();
  st.chunk_count = r.u32();
  st.replication = r.u32();
  return st;
}

void write_dirent(BufferWriter& w, const DirEntry& e) {
  w.str(e.name);
  w.boolean(e.is_dir);
  w.u64(e.size);
}

DirEntry read_dirent(BufferReader& r) {
  DirEntry e;
  e.name = r.str();
  e.is_dir = r.boolean();
  e.size = r.u64();
  return e;
}

void write_chunk_location(BufferWriter& w, const ChunkLocation& loc) {
  w.u64(loc.chunk_id);
  w.u32(loc.index);
  w.u32(loc.size);
  w.u32(loc.checksum);
  w.u32(static_cast<uint32_t>(loc.replicas.size()));
  for (size_t i = 0; i < loc.replicas.size(); ++i) {
    w.u32(loc.replicas[i]);
    write_endpoint(w, loc.endpoints[i]);
  }
}

ChunkLocation read_chunk_location(BufferReader& r) {
  ChunkLocation loc;
  loc.chunk_id = r.u64();
  loc.index = r.u32();
  loc.size = r.u32();
  loc.checksum = r.u32();
  uint32_t n = r.u32();
  loc.replicas.reserve(n);
  loc.endpoints.reserve(n);
  for (uint32_t i = 0; i < n; ++i) {
    loc.replicas.push_back(r.u32());
    loc.endpoints.push_back(read_endpoint(r));
  }
  return loc;
}

}  // namespace mdfs
