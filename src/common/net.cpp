#include "mdfs/common/net.hpp"

#include "mdfs/common/logger.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

namespace mdfs {
namespace {

bool set_nonblock(int fd, bool on) {
  int flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0) {
    return false;
  }
  if (on) {
    flags |= O_NONBLOCK;
  } else {
    flags &= ~O_NONBLOCK;
  }
  return fcntl(fd, F_SETFL, flags) == 0;
}

void configure_socket(int fd) {
  int yes = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
#ifdef SO_NOSIGPIPE
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif
}

}  // namespace

int tcp_listen(const std::string& host, uint16_t port, uint16_t* bound_port) {
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) {
    return -1;
  }
  int yes = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  sockaddr_in addr {};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  if (host.empty() || host == "0.0.0.0") {
    addr.sin_addr.s_addr = INADDR_ANY;
  } else if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
    close_fd(fd);
    return -1;
  }
  if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    close_fd(fd);
    return -1;
  }
  if (listen(fd, 128) != 0) {
    close_fd(fd);
    return -1;
  }
  if (bound_port) {
    sockaddr_in actual {};
    socklen_t len = sizeof(actual);
    if (getsockname(fd, reinterpret_cast<sockaddr*>(&actual), &len) == 0) {
      *bound_port = ntohs(actual.sin_port);
    } else {
      *bound_port = port;
    }
  }
  return fd;
}

int tcp_connect(const std::string& host, uint16_t port, int timeout_ms) {
  addrinfo hints {};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* res = nullptr;
  std::string port_s = std::to_string(port);
  if (getaddrinfo(host.c_str(), port_s.c_str(), &hints, &res) != 0 || !res) {
    return -1;
  }
  int fd = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
  if (fd < 0) {
    freeaddrinfo(res);
    return -1;
  }
  configure_socket(fd);
  set_nonblock(fd, true);
  int rc = ::connect(fd, res->ai_addr, res->ai_addrlen);
  freeaddrinfo(res);
  if (rc != 0 && errno != EINPROGRESS) {
    close_fd(fd);
    return -1;
  }
  if (rc != 0) {
    fd_set wfds;
    FD_ZERO(&wfds);
    FD_SET(fd, &wfds);
    timeval tv {};
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    rc = select(fd + 1, nullptr, &wfds, nullptr, &tv);
    if (rc <= 0) {
      close_fd(fd);
      return -1;
    }
    int err = 0;
    socklen_t len = sizeof(err);
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
    if (err != 0) {
      close_fd(fd);
      return -1;
    }
  }
  set_nonblock(fd, false);
  set_timeouts(fd, timeout_ms);
  return fd;
}

void close_fd(int fd) {
  if (fd >= 0) {
    ::close(fd);
  }
}

bool set_timeouts(int fd, int timeout_ms) {
  timeval tv {};
  tv.tv_sec = timeout_ms / 1000;
  tv.tv_usec = (timeout_ms % 1000) * 1000;
  if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) != 0) {
    return false;
  }
  if (setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) != 0) {
    return false;
  }
  return true;
}

bool send_all(int fd, const void* data, size_t len) {
  const auto* p = static_cast<const uint8_t*>(data);
  size_t sent = 0;
  while (sent < len) {
#ifdef MSG_NOSIGNAL
    ssize_t n = ::send(fd, p + sent, len - sent, MSG_NOSIGNAL);
#else
    ssize_t n = ::send(fd, p + sent, len - sent, 0);
#endif
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    if (n == 0) {
      return false;
    }
    sent += static_cast<size_t>(n);
  }
  return true;
}

bool recv_all(int fd, void* data, size_t len) {
  auto* p = static_cast<uint8_t*>(data);
  size_t got = 0;
  while (got < len) {
    ssize_t n = ::recv(fd, p + got, len - got, 0);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    if (n == 0) {
      return false;
    }
    got += static_cast<size_t>(n);
  }
  return true;
}

bool send_message(int fd, const Message& msg) {
  if (msg.payload.size() > kMaxPayloadBytes) {
    return false;
  }
  uint8_t hdr[20];
  auto put32 = [&](int off, uint32_t v) {
    hdr[off] = static_cast<uint8_t>(v & 0xff);
    hdr[off + 1] = static_cast<uint8_t>((v >> 8) & 0xff);
    hdr[off + 2] = static_cast<uint8_t>((v >> 16) & 0xff);
    hdr[off + 3] = static_cast<uint8_t>((v >> 24) & 0xff);
  };
  auto put64 = [&](int off, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
      hdr[off + i] = static_cast<uint8_t>((v >> (8 * i)) & 0xff);
    }
  };
  put32(0, kMagic);
  hdr[4] = kProtocolVersion;
  hdr[5] = static_cast<uint8_t>(msg.opcode);
  hdr[6] = 0;
  hdr[7] = 0;
  put64(8, msg.request_id);
  put32(16, static_cast<uint32_t>(msg.payload.size()));
  if (!send_all(fd, hdr, sizeof(hdr))) {
    return false;
  }
  if (!msg.payload.empty() && !send_all(fd, msg.payload.data(), msg.payload.size())) {
    return false;
  }
  return true;
}

bool recv_message(int fd, Message& msg) {
  uint8_t hdr[20];
  if (!recv_all(fd, hdr, sizeof(hdr))) {
    return false;
  }
  auto get32 = [&](int off) {
    return static_cast<uint32_t>(hdr[off]) | (static_cast<uint32_t>(hdr[off + 1]) << 8) |
           (static_cast<uint32_t>(hdr[off + 2]) << 16) | (static_cast<uint32_t>(hdr[off + 3]) << 24);
  };
  auto get64 = [&](int off) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) {
      v |= static_cast<uint64_t>(hdr[off + i]) << (8 * i);
    }
    return v;
  };
  if (get32(0) != kMagic || hdr[4] != kProtocolVersion) {
    return false;
  }
  msg.opcode = static_cast<Opcode>(hdr[5]);
  msg.request_id = get64(8);
  uint32_t plen = get32(16);
  if (plen > kMaxPayloadBytes) {
    return false;
  }
  msg.payload.assign(plen, 0);
  if (plen > 0 && !recv_all(fd, msg.payload.data(), plen)) {
    return false;
  }
  return true;
}

RpcClient::RpcClient(std::string host, uint16_t port, int timeout_ms)
    : host_(std::move(host)), port_(port), timeout_ms_(timeout_ms) {}

RpcClient::~RpcClient() { close(); }

void RpcClient::close() {
  if (fd_ >= 0) {
    close_fd(fd_);
    fd_ = -1;
  }
}

bool RpcClient::ensure_connected() {
  if (fd_ >= 0) {
    return true;
  }
  fd_ = tcp_connect(host_, port_, timeout_ms_);
  return fd_ >= 0;
}

bool RpcClient::call(Opcode op, const std::vector<uint8_t>& payload, Message& response) {
  if (!ensure_connected()) {
    return false;
  }
  Message req;
  req.opcode = op;
  req.request_id = next_id_++;
  req.payload = payload;
  if (!send_message(fd_, req) || !recv_message(fd_, response)) {
    close();
    if (!ensure_connected()) {
      return false;
    }
    req.request_id = next_id_++;
    if (!send_message(fd_, req) || !recv_message(fd_, response)) {
      close();
      return false;
    }
  }
  return true;
}

TcpServer::~TcpServer() { stop(); }

bool TcpServer::start(const std::string& host, uint16_t port, int workers,
                      ConnectionHandler handler) {
  if (running_) {
    return false;
  }
  listen_fd_ = tcp_listen(host, port, &port_);
  if (listen_fd_ < 0) {
    log_error("failed to listen on " + host + ":" + std::to_string(port));
    return false;
  }
  handler_ = std::move(handler);
  pool_ = std::make_unique<ThreadPool>(workers);
  running_ = true;
  accept_thread_ = std::make_unique<std::thread>([this] { accept_loop(); });
  log_info("listening on port " + std::to_string(port_));
  return true;
}

void TcpServer::stop() {
  if (!running_ && listen_fd_ < 0) {
    return;
  }
  running_ = false;
  if (listen_fd_ >= 0) {
    ::shutdown(listen_fd_, SHUT_RDWR);
    close_fd(listen_fd_);
    listen_fd_ = -1;
  }
  if (accept_thread_ && accept_thread_->joinable()) {
    accept_thread_->join();
  }
  accept_thread_.reset();
  if (pool_) {
    pool_->stop();
    pool_.reset();
  }
}

void TcpServer::accept_loop() {
  while (running_) {
    sockaddr_in addr {};
    socklen_t len = sizeof(addr);
    int cfd = ::accept(listen_fd_, reinterpret_cast<sockaddr*>(&addr), &len);
    if (cfd < 0) {
      if (!running_) {
        break;
      }
      if (errno == EINTR) {
        continue;
      }
      continue;
    }
    configure_socket(cfd);
    set_timeouts(cfd, 30000);
    pool_->submit([this, cfd] {
      handler_(cfd);
      close_fd(cfd);
    });
  }
}

}  // namespace mdfs
