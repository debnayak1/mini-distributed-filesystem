#pragma once

#include "mdfs/common/thread_pool.hpp"
#include "mdfs/common/types.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace mdfs {

struct Message {
  Opcode opcode = Opcode::Ping;
  RequestId request_id = 0;
  std::vector<uint8_t> payload;
};

int tcp_listen(const std::string& host, uint16_t port, uint16_t* bound_port = nullptr);
int tcp_connect(const std::string& host, uint16_t port, int timeout_ms);
void close_fd(int fd);
bool set_timeouts(int fd, int timeout_ms);
bool send_all(int fd, const void* data, size_t len);
bool recv_all(int fd, void* data, size_t len);
bool send_message(int fd, const Message& msg);
bool recv_message(int fd, Message& msg);

class RpcClient {
 public:
  RpcClient(std::string host, uint16_t port, int timeout_ms = kRpcTimeoutMs);
  ~RpcClient();

  RpcClient(const RpcClient&) = delete;
  RpcClient& operator=(const RpcClient&) = delete;

  bool call(Opcode op, const std::vector<uint8_t>& payload, Message& response);
  bool connected() const { return fd_ >= 0; }
  void close();

 private:
  bool ensure_connected();

  std::string host_;
  uint16_t port_;
  int timeout_ms_;
  int fd_ = -1;
  RequestId next_id_ = 1;
};

using ConnectionHandler = std::function<void(int client_fd)>;

class TcpServer {
 public:
  TcpServer() = default;
  ~TcpServer();

  bool start(const std::string& host, uint16_t port, int workers, ConnectionHandler handler);
  void stop();
  uint16_t port() const { return port_; }
  bool running() const { return running_; }

 private:
  void accept_loop();

  int listen_fd_ = -1;
  uint16_t port_ = 0;
  bool running_ = false;
  ConnectionHandler handler_;
  std::unique_ptr<ThreadPool> pool_;
  std::unique_ptr<std::thread> accept_thread_;
};

}  // namespace mdfs
