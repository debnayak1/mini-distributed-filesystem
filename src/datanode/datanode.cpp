#include "mdfs/datanode/datanode.hpp"

#include "mdfs/common/crc32.hpp"
#include "mdfs/common/logger.hpp"
#include "mdfs/common/protocol.hpp"
#include "mdfs/common/util.hpp"

#include <chrono>

namespace mdfs {

DataNodeServer::DataNodeServer(DataNodeConfig cfg)
    : cfg_(std::move(cfg)), store_(cfg_.data_dir) {
  node_id_ = cfg_.node_id;
}

DataNodeServer::~DataNodeServer() { stop(); }

bool DataNodeServer::start() {
  if (!store_.init()) {
    return false;
  }
  running_ = true;
  if (!server_.start(cfg_.bind_host, cfg_.port, cfg_.worker_threads,
                     [this](int fd) { handle_client(fd); })) {
    running_ = false;
    return false;
  }
  cfg_.port = server_.port();
  if (!register_with_master()) {
    log_error("failed to register with master");
    stop();
    return false;
  }
  hb_thread_ = std::thread([this] { heartbeat_loop(); });
  log_info("datanode " + std::to_string(node_id_) + " started on port " +
           std::to_string(server_.port()));
  return true;
}

void DataNodeServer::stop() {
  if (!running_ && !server_.running()) {
    return;
  }
  running_ = false;
  server_.stop();
  if (hb_thread_.joinable()) {
    hb_thread_.join();
  }
}

bool DataNodeServer::register_with_master() {
  for (int attempt = 0; attempt < 20 && running_; ++attempt) {
    RpcClient client(cfg_.master_host, cfg_.master_port, kRpcTimeoutMs);
    BufferWriter w;
    w.u32(node_id_);
    Endpoint ep{cfg_.advertise_host, cfg_.port};
    write_endpoint(w, ep);
    Message resp;
    if (client.call(Opcode::RegisterDataNode, w.data(), resp)) {
      try {
        BufferReader r(resp.payload);
        auto st = read_status(r);
        if (st.status == Status::Ok) {
          node_id_ = r.u32();
          log_info("registered as datanode " + std::to_string(node_id_));
          return true;
        }
        log_warn("register rejected: " + st.message);
      } catch (const std::exception& e) {
        log_warn(std::string("register parse error: ") + e.what());
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
  }
  return false;
}

void DataNodeServer::heartbeat_loop() {
  int ticks = 0;
  while (running_) {
    RpcClient client(cfg_.master_host, cfg_.master_port, kRpcTimeoutMs);
    BufferWriter w;
    w.u32(node_id_);
    w.u64(store_.chunk_count());
    w.u64(store_.free_bytes());
    bool inventory = (ticks % 5 == 0);
    w.boolean(inventory);
    if (inventory) {
      auto ids = store_.list();
      w.u32(static_cast<uint32_t>(ids.size()));
      for (ChunkId id : ids) {
        w.u64(id);
      }
    }
    Message resp;
    if (!client.call(Opcode::Heartbeat, w.data(), resp)) {
      log_warn("heartbeat failed; will retry register");
      register_with_master();
    } else {
      try {
        BufferReader r(resp.payload);
        auto st = read_status(r);
        if (st.status == Status::NotFound) {
          register_with_master();
        }
      } catch (...) {
      }
    }
    ++ticks;
    for (int i = 0; i < kHeartbeatIntervalMs / 100 && running_; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
  }
}

void DataNodeServer::handle_client(int fd) {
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

Status DataNodeServer::copy_from_peer(ChunkId id, const Endpoint& source,
                                      uint32_t expected_checksum) {
  RpcClient client(source.host, source.port, kRpcTimeoutMs);
  BufferWriter w;
  w.u64(id);
  Message resp;
  if (!client.call(Opcode::ReadChunk, w.data(), resp)) {
    return Status::Unavailable;
  }
  BufferReader r(resp.payload);
  auto st = read_status(r);
  if (st.status != Status::Ok) {
    return st.status;
  }
  uint32_t checksum = r.u32();
  uint32_t size = r.u32();
  std::string data = r.bytes(size);
  if (expected_checksum != 0 && checksum != expected_checksum) {
    return Status::ChecksumMismatch;
  }
  return store_.write(id, data, checksum);
}

std::vector<uint8_t> DataNodeServer::handle_rpc(Opcode op, const std::vector<uint8_t>& payload) {
  BufferReader r(payload);
  BufferWriter w;
  switch (op) {
    case Opcode::Ping: {
      write_status(w, Status::Ok);
      w.u32(node_id_);
      break;
    }
    case Opcode::WriteChunk: {
      ChunkId id = r.u64();
      uint32_t checksum = r.u32();
      uint32_t size = r.u32();
      std::string data = r.bytes(size);
      Status st = store_.write(id, data, checksum);
      write_status(w, st, st == Status::Ok ? "" : status_name(st));
      break;
    }
    case Opcode::ReadChunk: {
      ChunkId id = r.u64();
      std::string data;
      uint32_t checksum = 0;
      Status st = store_.read(id, data, checksum);
      write_status(w, st, st == Status::Ok ? "" : status_name(st));
      if (st == Status::Ok) {
        w.u32(checksum);
        w.u32(static_cast<uint32_t>(data.size()));
        w.bytes(data);
      }
      break;
    }
    case Opcode::DeleteChunk: {
      ChunkId id = r.u64();
      Status st = store_.remove(id);
      write_status(w, st);
      break;
    }
    case Opcode::CopyChunk: {
      ChunkId id = r.u64();
      Endpoint source = read_endpoint(r);
      uint32_t checksum = r.u32();
      Status st = copy_from_peer(id, source, checksum);
      write_status(w, st, st == Status::Ok ? "" : status_name(st));
      break;
    }
    case Opcode::ListChunks: {
      auto ids = store_.list();
      write_status(w, Status::Ok);
      w.u32(static_cast<uint32_t>(ids.size()));
      for (ChunkId id : ids) {
        w.u64(id);
      }
      break;
    }
    default: {
      write_status(w, Status::InvalidArgument, "unknown datanode opcode");
      break;
    }
  }
  return w.take();
}

}  // namespace mdfs
