#include "mdfs/client/client.hpp"
#include "mdfs/common/logger.hpp"
#include "mdfs/common/util.hpp"

#include <iostream>
#include <string>

namespace {

void usage(const char* argv0) {
  std::cerr
      << "Usage: " << argv0 << " [--master HOST:PORT] <command> [args]\n"
      << "Commands:\n"
      << "  put <local> <remote>\n"
      << "  get <remote> <local>\n"
      << "  cat <remote>\n"
      << "  ls [path]\n"
      << "  mkdir <path>\n"
      << "  rm <path>\n"
      << "  stat <path>\n"
      << "  layout <path>\n"
      << "  status\n"
      << "  write <remote>   (reads stdin)\n";
}

int fail(mdfs::Status st) {
  std::cerr << "error: " << mdfs::status_name(st) << "\n";
  return 1;
}

}  // namespace

int main(int argc, char** argv) {
  mdfs::ClientConfig cfg;
  int i = 1;
  if (i < argc && std::string(argv[i]) == "--master") {
    if (i + 1 >= argc || !mdfs::parse_host_port(argv[i + 1], cfg.master_host, cfg.master_port)) {
      usage(argv[0]);
      return 2;
    }
    i += 2;
  }
  if (i >= argc) {
    usage(argv[0]);
    return 2;
  }
  std::string cmd = argv[i++];
  mdfs::Logger::instance().set_name("mdfs");
  mdfs::Logger::instance().set_level(mdfs::LogLevel::Error);
  mdfs::Client client(cfg);

  if (cmd == "put") {
    if (i + 1 >= argc) {
      usage(argv[0]);
      return 2;
    }
    auto st = client.put_file(argv[i], argv[i + 1]);
    return st == mdfs::Status::Ok ? 0 : fail(st);
  }
  if (cmd == "get") {
    if (i + 1 >= argc) {
      usage(argv[0]);
      return 2;
    }
    auto st = client.get_file(argv[i], argv[i + 1]);
    return st == mdfs::Status::Ok ? 0 : fail(st);
  }
  if (cmd == "cat") {
    if (i >= argc) {
      usage(argv[0]);
      return 2;
    }
    std::string data;
    auto st = client.get_bytes(argv[i], data);
    if (st != mdfs::Status::Ok) {
      return fail(st);
    }
    std::cout << data;
    return 0;
  }
  if (cmd == "ls") {
    std::string path = i < argc ? argv[i] : "/";
    std::vector<mdfs::DirEntry> entries;
    auto st = client.list(path, entries);
    if (st != mdfs::Status::Ok) {
      return fail(st);
    }
    for (const auto& e : entries) {
      std::cout << (e.is_dir ? "d " : "f ") << e.size << " " << e.name << "\n";
    }
    return 0;
  }
  if (cmd == "mkdir") {
    if (i >= argc) {
      usage(argv[0]);
      return 2;
    }
    auto st = client.mkdir(argv[i]);
    return st == mdfs::Status::Ok ? 0 : fail(st);
  }
  if (cmd == "rm") {
    if (i >= argc) {
      usage(argv[0]);
      return 2;
    }
    auto st = client.remove(argv[i]);
    return st == mdfs::Status::Ok ? 0 : fail(st);
  }
  if (cmd == "stat") {
    if (i >= argc) {
      usage(argv[0]);
      return 2;
    }
    mdfs::FileStat stt;
    auto st = client.stat(argv[i], stt);
    if (st != mdfs::Status::Ok) {
      return fail(st);
    }
    std::cout << (stt.is_dir ? "dir " : "file ") << stt.path << " size=" << stt.size
              << " chunks=" << stt.chunk_count << " replication=" << stt.replication << "\n";
    return 0;
  }
  if (cmd == "layout") {
    if (i >= argc) {
      usage(argv[0]);
      return 2;
    }
    mdfs::FileStat stt;
    std::vector<mdfs::ChunkLocation> chunks;
    auto st = client.get_layout(argv[i], stt, chunks);
    if (st != mdfs::Status::Ok) {
      return fail(st);
    }
    std::cout << stt.path << " size=" << stt.size << " chunks=" << chunks.size() << "\n";
    for (const auto& c : chunks) {
      std::cout << "  chunk " << c.index << " id=" << c.chunk_id << " size=" << c.size
                << " replicas=";
      for (size_t r = 0; r < c.replicas.size(); ++r) {
        if (r) {
          std::cout << ",";
        }
        std::cout << c.replicas[r];
      }
      std::cout << "\n";
    }
    return 0;
  }
  if (cmd == "status") {
    std::string report;
    auto st = client.cluster_status(report);
    if (st != mdfs::Status::Ok) {
      return fail(st);
    }
    std::cout << report;
    return 0;
  }
  if (cmd == "write") {
    if (i >= argc) {
      usage(argv[0]);
      return 2;
    }
    std::string data((std::istreambuf_iterator<char>(std::cin)), std::istreambuf_iterator<char>());
    auto st = client.put_bytes(argv[i], data);
    return st == mdfs::Status::Ok ? 0 : fail(st);
  }

  usage(argv[0]);
  return 2;
}
