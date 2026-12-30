#include "mdfs/master/master.hpp"

#include "mdfs/common/logger.hpp"
#include "mdfs/common/protocol.hpp"
#include "mdfs/common/util.hpp"

#include <chrono>
#include <sstream>

namespace mdfs {

MasterServer::MasterServer(MasterConfig cfg) : cfg_(std::move(cfg)), meta_(cfg_) {}

MasterServer::~MasterServer() { stop(); }

bool MasterServer::start() {
  if (!ensure_dir(cfg_.data_dir)) {
    log_error("cannot create master data dir " + cfg_.data_dir);
    return false;
  }
  if (!meta_.load()) {
    return false;
  }
  running_ = true;
  if (!server_.start(cfg_.bind_host, cfg_.port, cfg_.worker_threads,
                     [this](int fd) { handle_client(fd); })) {
    running_ = false;
    return false;
  }
  bg_thread_ = std::thread([this] { background_loop(); });
  log_info("master started on port " + std::to_string(server_.port()));
  return true;
}

void MasterServer::stop() {
  if (!running_ && !server_.running()) {
    return;
  }
  running_ = false;
  server_.stop();
  if (bg_thread_.joinable()) {
    bg_thread_.join();
  }
  meta_.persist();
}

void MasterServer::handle_client(int fd) {
  while (running_) {
    Message req;
    if (!recv_message(fd, req)) {
      break;
    }
    Message resp;
    resp.opcode = req.opcode;
    resp.request_id = req.request_id;
    try {
      resp.payload = handle_rpc(req.opcode, req.payload);
    } catch (const ProtocolError& e) {
      BufferWriter w;
      write_status(w, Status::InvalidArgument, e.what());
      resp.payload = w.take();
    } catch (const std::exception& e) {
      BufferWriter w;
      write_status(w, Status::Internal, e.what());
      resp.payload = w.take();
    }
    if (!send_message(fd, resp)) {
      break;
    }
  }
}

void MasterServer::background_loop() {
  while (running_) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    if (!running_) {
      break;
    }
    meta_.expire_dead_nodes();
    meta_.expire_leases();
    handle_rereplication();
  }
}

void MasterServer::handle_rereplication() {
  auto tasks = meta_.plan_rereplication();
  for (const auto& task : tasks) {
    RpcClient client(task.target_ep.host, task.target_ep.port, kRpcTimeoutMs);
    BufferWriter w;
    w.u64(task.chunk_id);
    write_endpoint(w, task.source_ep);
    w.u32(task.checksum);
    Message resp;
    if (!client.call(Opcode::CopyChunk, w.data(), resp)) {
      log_warn("re-replication copy failed for chunk " + std::to_string(task.chunk_id));
      continue;
    }
    try {
      BufferReader r(resp.payload);
      auto st = read_status(r);
      if (st.status == Status::Ok) {
        meta_.apply_replica(task.chunk_id, task.target);
        log_info("re-replicated chunk " + std::to_string(task.chunk_id) + " to node " +
                 std::to_string(task.target));
      } else {
        log_warn("re-replication rejected: " + st.message);
      }
    } catch (const std::exception& e) {
      log_warn(std::string("re-replication parse error: ") + e.what());
    }
  }
}

std::vector<uint8_t> MasterServer::handle_rpc(Opcode op, const std::vector<uint8_t>& payload) {
  BufferReader r(payload);
  BufferWriter w;
  switch (op) {
    case Opcode::RegisterDataNode: {
      NodeId id = r.u32();
      Endpoint ep = read_endpoint(r);
      NodeId assigned = 0;
      Status st = meta_.register_datanode(id, ep, assigned);
      write_status(w, st);
      w.u32(assigned);
      w.u32(meta_.chunk_size());
      w.u32(meta_.replication());
      break;
    }
    case Opcode::Heartbeat: {
      NodeId id = r.u32();
      uint64_t chunks = r.u64();
      uint64_t free_bytes = r.u64();
      bool has_inv = r.boolean();
      std::vector<ChunkId> inv;
      if (has_inv) {
        uint32_t n = r.u32();
        inv.reserve(n);
        for (uint32_t i = 0; i < n; ++i) {
          inv.push_back(r.u64());
        }
      }
      Status st = meta_.heartbeat(id, chunks, free_bytes, inv, has_inv);
      write_status(w, st);
      break;
    }
    case Opcode::CreateFile: {
      Status st = meta_.create_file(r.str());
      write_status(w, st);
      break;
    }
    case Opcode::Mkdir: {
      Status st = meta_.mkdir(r.str());
      write_status(w, st);
      break;
    }
    case Opcode::Delete: {
      Status st = meta_.remove(r.str());
      write_status(w, st);
      break;
    }
    case Opcode::List: {
      std::vector<DirEntry> entries;
      Status st = meta_.list(r.str(), entries);
      write_status(w, st);
      w.u32(static_cast<uint32_t>(entries.size()));
      for (const auto& e : entries) {
        write_dirent(w, e);
      }
      break;
    }
    case Opcode::Stat: {
      FileStat stt;
      Status st = meta_.stat(r.str(), stt);
      write_status(w, st);
      write_stat(w, stt);
      break;
    }
    case Opcode::Open: {
      std::string path = r.str();
      auto mode = static_cast<OpenMode>(r.u8());
      std::string owner = r.str();
      FileId fid = 0;
      FileStat stt;
      Status st = meta_.open(path, mode, owner, fid, stt);
      write_status(w, st);
      w.u64(fid);
      write_stat(w, stt);
      w.u32(meta_.chunk_size());
      break;
    }
    case Opcode::Close: {
      FileId fid = r.u64();
      std::string owner = r.str();
      Status st = meta_.close(fid, owner);
      write_status(w, st);
      break;
    }
    case Opcode::AllocateChunk: {
      FileId fid = r.u64();
      uint32_t index = r.u32();
      std::string owner = r.str();
      ChunkLocation loc;
      Status st = meta_.allocate_chunk(fid, index, owner, loc);
      write_status(w, st);
      write_chunk_location(w, loc);
      break;
    }
    case Opcode::CommitChunk: {
      FileId fid = r.u64();
      ChunkId cid = r.u64();
      uint32_t size = r.u32();
      uint32_t checksum = r.u32();
      uint32_t n = r.u32();
      std::vector<NodeId> reps;
      for (uint32_t i = 0; i < n; ++i) {
        reps.push_back(r.u32());
      }
      std::string owner = r.str();
      Status st = meta_.commit_chunk(fid, cid, size, checksum, reps, owner);
      write_status(w, st);
      break;
    }
    case Opcode::GetFileLayout: {
      FileStat stt;
      std::vector<ChunkLocation> chunks;
      Status st = meta_.get_layout(r.str(), stt, chunks);
      write_status(w, st);
      write_stat(w, stt);
      w.u32(meta_.chunk_size());
      w.u32(static_cast<uint32_t>(chunks.size()));
      for (const auto& c : chunks) {
        write_chunk_location(w, c);
      }
      break;
    }
    case Opcode::ClusterStatus: {
      auto nodes = meta_.all_nodes();
      write_status(w, Status::Ok);
      w.u32(static_cast<uint32_t>(nodes.size()));
      uint64_t now = now_ms();
      for (const auto& n : nodes) {
        w.u32(n.id);
        write_endpoint(w, n.endpoint);
        bool alive = n.alive && now - n.last_heartbeat_ms <= kHeartbeatTimeoutMs;
        w.boolean(alive);
        w.u64(n.chunk_count);
        w.u64(n.free_bytes);
      }
      break;
    }
    default: {
      write_status(w, Status::InvalidArgument, "unknown master opcode");
      break;
    }
  }
  return w.take();
}

}  // namespace mdfs
