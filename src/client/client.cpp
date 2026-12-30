#include "mdfs/client/client.hpp"

#include "mdfs/common/crc32.hpp"
#include "mdfs/common/logger.hpp"
#include "mdfs/common/protocol.hpp"
#include "mdfs/common/util.hpp"

#include <algorithm>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

namespace mdfs {

Client::Client(ClientConfig cfg) : cfg_(std::move(cfg)), owner_id_(random_token(8)) {}

bool Client::master_call(Opcode op, const std::vector<uint8_t>& payload, Message& resp,
                         BufferReader& reader, Status& status) {
  RpcClient rpc(cfg_.master_host, cfg_.master_port, cfg_.timeout_ms);
  if (!rpc.call(op, payload, resp)) {
    status = Status::Unavailable;
    return false;
  }
  reader = BufferReader(resp.payload);
  try {
    auto st = read_status(reader);
    status = st.status;
    return true;
  } catch (const std::exception&) {
    status = Status::Internal;
    return false;
  }
}

Status Client::mkdir(const std::string& path) {
  BufferWriter w;
  w.str(normalize_path(path));
  Message resp;
  BufferReader r(resp.payload);
  Status st = Status::Internal;
  if (!master_call(Opcode::Mkdir, w.data(), resp, r, st)) {
    return st;
  }
  return st;
}

Status Client::create(const std::string& path) {
  BufferWriter w;
  w.str(normalize_path(path));
  Message resp;
  BufferReader r(resp.payload);
  Status st = Status::Internal;
  if (!master_call(Opcode::CreateFile, w.data(), resp, r, st)) {
    return st;
  }
  return st;
}

Status Client::remove(const std::string& path) {
  BufferWriter w;
  w.str(normalize_path(path));
  Message resp;
  BufferReader r(resp.payload);
  Status st = Status::Internal;
  if (!master_call(Opcode::Delete, w.data(), resp, r, st)) {
    return st;
  }
  return st;
}

Status Client::list(const std::string& path, std::vector<DirEntry>& out) {
  BufferWriter w;
  w.str(normalize_path(path));
  Message resp;
  BufferReader r(resp.payload);
  Status st = Status::Internal;
  if (!master_call(Opcode::List, w.data(), resp, r, st)) {
    return st;
  }
  if (st != Status::Ok) {
    return st;
  }
  uint32_t n = r.u32();
  out.clear();
  for (uint32_t i = 0; i < n; ++i) {
    out.push_back(read_dirent(r));
  }
  return Status::Ok;
}

Status Client::stat(const std::string& path, FileStat& out) {
  BufferWriter w;
  w.str(normalize_path(path));
  Message resp;
  BufferReader r(resp.payload);
  Status st = Status::Internal;
  if (!master_call(Opcode::Stat, w.data(), resp, r, st)) {
    return st;
  }
  if (st != Status::Ok) {
    return st;
  }
  out = read_stat(r);
  return Status::Ok;
}

Status Client::cluster_status(std::string& report) {
  Message resp;
  BufferReader r(resp.payload);
  Status st = Status::Internal;
  if (!master_call(Opcode::ClusterStatus, {}, resp, r, st)) {
    return st;
  }
  if (st != Status::Ok) {
    return st;
  }
  uint32_t n = r.u32();
  std::ostringstream out;
  out << "datanodes: " << n << "\n";
  for (uint32_t i = 0; i < n; ++i) {
    NodeId id = r.u32();
    Endpoint ep = read_endpoint(r);
    bool alive = r.boolean();
    uint64_t chunks = r.u64();
    uint64_t free_bytes = r.u64();
    out << "  node " << id << " " << ep.str() << (alive ? " ALIVE" : " DEAD")
        << " chunks=" << chunks << " free=" << free_bytes << "\n";
  }
  report = out.str();
  return Status::Ok;
}

Status Client::get_layout(const std::string& path, FileStat& st, std::vector<ChunkLocation>& chunks) {
  BufferWriter w;
  w.str(normalize_path(path));
  Message resp;
  BufferReader r(resp.payload);
  Status status = Status::Internal;
  if (!master_call(Opcode::GetFileLayout, w.data(), resp, r, status)) {
    return status;
  }
  if (status != Status::Ok) {
    return status;
  }
  st = read_stat(r);
  r.u32();  // chunk size
  uint32_t n = r.u32();
  chunks.clear();
  chunks.reserve(n);
  for (uint32_t i = 0; i < n; ++i) {
    chunks.push_back(read_chunk_location(r));
  }
  return Status::Ok;
}

Status Client::read_chunk_with_failover(const ChunkLocation& loc, std::string& data) {
  if (loc.endpoints.empty()) {
    return Status::Unavailable;
  }
  Status last = Status::Unavailable;
  for (const auto& ep : loc.endpoints) {
    RpcClient rpc(ep.host, ep.port, cfg_.timeout_ms);
    BufferWriter w;
    w.u64(loc.chunk_id);
    Message resp;
    if (!rpc.call(Opcode::ReadChunk, w.data(), resp)) {
      last = Status::Unavailable;
      continue;
    }
    try {
      BufferReader r(resp.payload);
      auto st = read_status(r);
      if (st.status != Status::Ok) {
        last = st.status;
        continue;
      }
      uint32_t checksum = r.u32();
      uint32_t size = r.u32();
      data = r.bytes(size);
      uint32_t actual = crc32(data.data(), data.size());
      if (actual != checksum || (loc.checksum != 0 && actual != loc.checksum)) {
        last = Status::ChecksumMismatch;
        continue;
      }
      return Status::Ok;
    } catch (const std::exception&) {
      last = Status::Internal;
    }
  }
  return last;
}

Status Client::write_chunk_replicas(const ChunkLocation& loc, const std::string& data,
                                    uint32_t checksum, std::vector<NodeId>& ok_replicas) {
  ok_replicas.clear();
  if (loc.endpoints.empty()) {
    return Status::Unavailable;
  }
  std::mutex mu;
  std::vector<std::thread> threads;
  std::vector<Status> results(loc.endpoints.size(), Status::Unavailable);
  for (size_t i = 0; i < loc.endpoints.size(); ++i) {
    threads.emplace_back([&, i] {
      const auto& ep = loc.endpoints[i];
      RpcClient rpc(ep.host, ep.port, cfg_.timeout_ms);
      BufferWriter w;
      w.u64(loc.chunk_id);
      w.u32(checksum);
      w.u32(static_cast<uint32_t>(data.size()));
      w.bytes(data);
      Message resp;
      Status st = Status::Unavailable;
      if (rpc.call(Opcode::WriteChunk, w.data(), resp)) {
        try {
          BufferReader r(resp.payload);
          st = read_status(r).status;
        } catch (...) {
          st = Status::Internal;
        }
      }
      std::lock_guard<std::mutex> lock(mu);
      results[i] = st;
    });
  }
  for (auto& t : threads) {
    t.join();
  }
  for (size_t i = 0; i < results.size(); ++i) {
    if (results[i] == Status::Ok) {
      ok_replicas.push_back(loc.replicas[i]);
    }
  }
  if (ok_replicas.empty()) {
    return Status::Unavailable;
  }
  return Status::Ok;
}

Status Client::put_bytes(const std::string& remote, const std::string& data) {
  std::string path = normalize_path(remote);
  FileStat existing;
  if (stat(path, existing) == Status::Ok) {
    if (existing.is_dir) {
      return Status::InvalidArgument;
    }
    Status rst = remove(path);
    if (rst != Status::Ok) {
      return rst;
    }
  }

  BufferWriter ow;
  ow.str(path);
  ow.u8(static_cast<uint8_t>(OpenMode::Write));
  ow.str(owner_id_);
  Message open_resp;
  BufferReader oresp(open_resp.payload);
  Status st = Status::Internal;
  if (!master_call(Opcode::Open, ow.data(), open_resp, oresp, st) || st != Status::Ok) {
    return st == Status::Ok ? Status::Unavailable : st;
  }
  FileId fid = oresp.u64();
  FileStat opened = read_stat(oresp);
  uint32_t chunk_size = oresp.u32();
  (void)opened;

  auto close_file = [&] {
    BufferWriter cw;
    cw.u64(fid);
    cw.str(owner_id_);
    Message close_resp;
    BufferReader cresp(close_resp.payload);
    Status cst = Status::Internal;
    master_call(Opcode::Close, cw.data(), close_resp, cresp, cst);
  };

  if (data.empty()) {
    close_file();
    return Status::Ok;
  }

  uint32_t nchunks =
      static_cast<uint32_t>((data.size() + chunk_size - 1) / chunk_size);
  for (uint32_t i = 0; i < nchunks; ++i) {
    size_t off = static_cast<size_t>(i) * chunk_size;
    size_t len = std::min(static_cast<size_t>(chunk_size), data.size() - off);
    std::string slice = data.substr(off, len);
    uint32_t checksum = crc32(slice.data(), slice.size());

    BufferWriter aw;
    aw.u64(fid);
    aw.u32(i);
    aw.str(owner_id_);
    Message alloc_resp;
    BufferReader aresp(alloc_resp.payload);
    Status ast = Status::Internal;
    if (!master_call(Opcode::AllocateChunk, aw.data(), alloc_resp, aresp, ast) || ast != Status::Ok) {
      close_file();
      return ast == Status::Ok ? Status::Unavailable : ast;
    }
    ChunkLocation loc = read_chunk_location(aresp);
    std::vector<NodeId> ok;
    Status wst = write_chunk_replicas(loc, slice, checksum, ok);
    if (wst != Status::Ok) {
      close_file();
      return wst;
    }

    BufferWriter cw;
    cw.u64(fid);
    cw.u64(loc.chunk_id);
    cw.u32(static_cast<uint32_t>(slice.size()));
    cw.u32(checksum);
    cw.u32(static_cast<uint32_t>(ok.size()));
    for (NodeId id : ok) {
      cw.u32(id);
    }
    cw.str(owner_id_);
    Message commit_resp;
    BufferReader cresp(commit_resp.payload);
    Status cst = Status::Internal;
    if (!master_call(Opcode::CommitChunk, cw.data(), commit_resp, cresp, cst) || cst != Status::Ok) {
      close_file();
      return cst == Status::Ok ? Status::Unavailable : cst;
    }
  }
  close_file();
  return Status::Ok;
}

Status Client::get_bytes(const std::string& remote, std::string& data) {
  std::string path = normalize_path(remote);
  BufferWriter ow;
  ow.str(path);
  ow.u8(static_cast<uint8_t>(OpenMode::Read));
  ow.str(owner_id_);
  Message open_resp;
  BufferReader oresp(open_resp.payload);
  Status st = Status::Internal;
  if (!master_call(Opcode::Open, ow.data(), open_resp, oresp, st) || st != Status::Ok) {
    return st == Status::Ok ? Status::Unavailable : st;
  }
  FileId fid = oresp.u64();

  BufferWriter lw;
  lw.str(path);
  Message layout_resp;
  BufferReader lresp(layout_resp.payload);
  Status lst = Status::Internal;
  if (!master_call(Opcode::GetFileLayout, lw.data(), layout_resp, lresp, lst) || lst != Status::Ok) {
    BufferWriter cw;
    cw.u64(fid);
    cw.str(owner_id_);
    Message close_resp;
    BufferReader cresp(close_resp.payload);
    Status cst = Status::Internal;
    master_call(Opcode::Close, cw.data(), close_resp, cresp, cst);
    return lst == Status::Ok ? Status::Unavailable : lst;
  }
  FileStat stt = read_stat(lresp);
  lresp.u32();  // chunk size
  uint32_t n = lresp.u32();
  data.clear();
  data.reserve(static_cast<size_t>(stt.size));
  Status last = Status::Ok;
  for (uint32_t i = 0; i < n; ++i) {
    ChunkLocation loc = read_chunk_location(lresp);
    std::string chunk;
    last = read_chunk_with_failover(loc, chunk);
    if (last != Status::Ok) {
      break;
    }
    data += chunk;
  }

  BufferWriter cw;
  cw.u64(fid);
  cw.str(owner_id_);
  Message close_resp;
  BufferReader cresp(close_resp.payload);
  Status cst = Status::Internal;
  master_call(Opcode::Close, cw.data(), close_resp, cresp, cst);
  return last;
}

Status Client::put_file(const std::string& local, const std::string& remote) {
  std::string data;
  if (!read_file(local, data)) {
    return Status::IoError;
  }
  return put_bytes(remote, data);
}

Status Client::get_file(const std::string& remote, const std::string& local) {
  std::string data;
  Status st = get_bytes(remote, data);
  if (st != Status::Ok) {
    return st;
  }
  if (!write_file_atomic(local, data)) {
    return Status::IoError;
  }
  return Status::Ok;
}

Status Client::read(const std::string& path, uint64_t offset, size_t len, std::string& out) {
  std::string data;
  Status st = get_bytes(path, data);
  if (st != Status::Ok) {
    return st;
  }
  if (offset >= data.size()) {
    out.clear();
    return Status::Ok;
  }
  size_t n = std::min(len, data.size() - static_cast<size_t>(offset));
  out = data.substr(static_cast<size_t>(offset), n);
  return Status::Ok;
}

Status Client::write(const std::string& path, uint64_t offset, const std::string& patch) {
  std::string data;
  FileStat stt;
  Status st = stat(path, stt);
  if (st == Status::Ok) {
    st = get_bytes(path, data);
    if (st != Status::Ok) {
      return st;
    }
  } else if (st != Status::NotFound) {
    return st;
  }
  if (offset > data.size()) {
    data.resize(static_cast<size_t>(offset), '\0');
  }
  if (offset + patch.size() > data.size()) {
    data.resize(static_cast<size_t>(offset) + patch.size());
  }
  std::copy(patch.begin(), patch.end(), data.begin() + static_cast<std::ptrdiff_t>(offset));
  return put_bytes(path, data);
}

}  // namespace mdfs
