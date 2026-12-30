#include "mdfs/common/logger.hpp"
#include "mdfs/common/util.hpp"
#include "mdfs/datanode/datanode.hpp"

#include <csignal>
#include <iostream>
#include <string>
#include <unistd.h>

namespace {
volatile sig_atomic_t g_stop = 0;

void on_signal(int) { g_stop = 1; }

void usage(const char* argv0) {
  std::cerr << "Usage: " << argv0
            << " [--host HOST] [--advertise HOST] [--port PORT] [--master HOST:PORT] "
               "[--data DIR] [--id N] [--debug]\n";
}
}  // namespace

int main(int argc, char** argv) {
  mdfs::DataNodeConfig cfg;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto need = [&](const char* name) -> std::string {
      if (i + 1 >= argc) {
        std::cerr << "missing value for " << name << "\n";
        std::exit(2);
      }
      return argv[++i];
    };
    if (a == "--host") {
      cfg.bind_host = need("--host");
    } else if (a == "--advertise") {
      cfg.advertise_host = need("--advertise");
    } else if (a == "--port") {
      cfg.port = mdfs::parse_port(need("--port"), cfg.port);
    } else if (a == "--master") {
      std::string hp = need("--master");
      if (!mdfs::parse_host_port(hp, cfg.master_host, cfg.master_port)) {
        std::cerr << "invalid --master, expected host:port\n";
        return 2;
      }
    } else if (a == "--data") {
      cfg.data_dir = need("--data");
    } else if (a == "--id") {
      cfg.node_id = static_cast<mdfs::NodeId>(std::stoul(need("--id")));
    } else if (a == "--debug") {
      mdfs::Logger::instance().set_level(mdfs::LogLevel::Debug);
    } else if (a == "--help" || a == "-h") {
      usage(argv[0]);
      return 0;
    } else {
      usage(argv[0]);
      return 2;
    }
  }

  mdfs::Logger::instance().set_name("mdfs-datanode");
  mdfs::DataNodeServer server(cfg);
  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);
  if (!server.start()) {
    return 1;
  }
  while (!g_stop) {
    pause();
  }
  server.stop();
  return 0;
}
