#pragma once

#include "test_harness.hpp"

#include "mdfs/client/client.hpp"
#include "mdfs/common/net.hpp"
#include "mdfs/common/util.hpp"

#include <algorithm>
#include <chrono>
#include <climits>
#include <csignal>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

inline uint16_t free_port() {
  uint16_t port = 0;
  int fd = mdfs::tcp_listen("127.0.0.1", 0, &port);
  CHECK(fd >= 0);
  mdfs::close_fd(fd);
  return port;
}

inline pid_t spawn_proc(const std::vector<std::string>& args) {
  pid_t pid = fork();
  CHECK(pid >= 0);
  if (pid == 0) {
    std::vector<char*> argv;
    for (const auto& a : args) {
      argv.push_back(const_cast<char*>(a.c_str()));
    }
    argv.push_back(nullptr);
    execv(argv[0], argv.data());
    _exit(127);
  }
  return pid;
}

inline void stop_pid(pid_t pid) {
  if (pid <= 0) {
    return;
  }
  kill(pid, SIGTERM);
  int status = 0;
  for (int i = 0; i < 50; ++i) {
    pid_t r = waitpid(pid, &status, WNOHANG);
    if (r == pid) {
      return;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  kill(pid, SIGKILL);
  waitpid(pid, &status, 0);
}

inline int count_token(const std::string& report, const std::string& token) {
  int n = 0;
  size_t pos = 0;
  while ((pos = report.find(token, pos)) != std::string::npos) {
    ++n;
    pos += token.size();
  }
  return n;
}

struct Cluster {
  std::string root;
  uint16_t master_port = 0;
  std::vector<uint16_t> dn_ports;
  pid_t master = -1;
  std::vector<pid_t> datanodes;
  std::vector<uint32_t> node_ids;
  uint32_t replication = 3;
  uint32_t chunk_size = 64 * 1024;
  int next_dn_index = 0;

  void start(int n = 3, uint32_t repl = 3) {
    replication = repl;
    root = std::string("/tmp/mdfs-cluster-") + std::to_string(getpid()) + "-" +
           mdfs::random_token(4);
    mdfs::ensure_dir(root);
    master_port = free_port();
    master = spawn_proc({MDFS_MASTER_BIN, "--host", "127.0.0.1", "--port",
                         std::to_string(master_port), "--data", root + "/master", "--chunk-size",
                         std::to_string(chunk_size), "--replication", std::to_string(replication)});
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    for (int i = 0; i < n; ++i) {
      add_datanode();
    }
    wait_alive(n);
  }

  uint32_t add_datanode() {
    int i = next_dn_index++;
    uint16_t p = free_port();
    uint32_t id = static_cast<uint32_t>(i + 1);
    pid_t pid = spawn_proc({MDFS_DATANODE_BIN, "--host", "127.0.0.1", "--advertise", "127.0.0.1",
                            "--port", std::to_string(p), "--master",
                            "127.0.0.1:" + std::to_string(master_port), "--data",
                            root + "/dn" + std::to_string(i), "--id", std::to_string(id)});
    dn_ports.push_back(p);
    datanodes.push_back(pid);
    node_ids.push_back(id);
    return id;
  }

  void wait_alive(int expected) {
    mdfs::Client c = client();
    for (int i = 0; i < 50; ++i) {
      std::string report;
      if (c.cluster_status(report) == mdfs::Status::Ok && count_token(report, "ALIVE") >= expected) {
        return;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    throw std::runtime_error("cluster did not become ready");
  }

  bool wait_dead(int min_dead, int timeout_ms) {
    mdfs::Client c = client();
    auto start = std::chrono::steady_clock::now();
    while (true) {
      std::string report;
      if (c.cluster_status(report) == mdfs::Status::Ok && count_token(report, "DEAD") >= min_dead) {
        return true;
      }
      auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::steady_clock::now() - start)
                         .count();
      if (elapsed >= timeout_ms) {
        return false;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
  }

  mdfs::Client client() {
    mdfs::ClientConfig cfg;
    cfg.master_host = "127.0.0.1";
    cfg.master_port = master_port;
    return mdfs::Client(cfg);
  }

  void kill_datanode(size_t idx) {
    CHECK(idx < datanodes.size());
    stop_pid(datanodes[idx]);
    datanodes[idx] = -1;
  }

  void kill_node_id(uint32_t id) {
    for (size_t i = 0; i < node_ids.size(); ++i) {
      if (node_ids[i] == id && datanodes[i] > 0) {
        kill_datanode(i);
        return;
      }
    }
    throw std::runtime_error("node id not found");
  }

  void stop() {
    for (pid_t pid : datanodes) {
      stop_pid(pid);
    }
    stop_pid(master);
  }
};

inline std::string pattern(size_t n, char seed) {
  std::string s(n, '\0');
  for (size_t i = 0; i < n; ++i) {
    s[i] = static_cast<char>(seed + (i % 23));
  }
  return s;
}

inline uint32_t min_replicas(const std::vector<mdfs::ChunkLocation>& chunks) {
  uint32_t m = UINT32_MAX;
  for (const auto& c : chunks) {
    m = std::min(m, static_cast<uint32_t>(c.replicas.size()));
  }
  return chunks.empty() ? 0 : m;
}
