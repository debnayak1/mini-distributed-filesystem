#include "mdfs/client/client.hpp"
#include "mdfs/common/util.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

double ms_since(Clock::time_point start) {
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

double percentile(std::vector<double> values, double p) {
  if (values.empty()) {
    return 0;
  }
  std::sort(values.begin(), values.end());
  double idx = (p / 100.0) * static_cast<double>(values.size() - 1);
  size_t lo = static_cast<size_t>(std::floor(idx));
  size_t hi = static_cast<size_t>(std::ceil(idx));
  if (lo == hi) {
    return values[lo];
  }
  double w = idx - static_cast<double>(lo);
  return values[lo] * (1.0 - w) + values[hi] * w;
}

void print_latency(const std::string& label, const std::vector<double>& samples) {
  if (samples.empty()) {
    std::cout << label << " no samples\n";
    return;
  }
  double sum = std::accumulate(samples.begin(), samples.end(), 0.0);
  auto [mn, mx] = std::minmax_element(samples.begin(), samples.end());
  std::cout << label << " n=" << samples.size() << " min=" << *mn << " ms"
            << " avg=" << (sum / static_cast<double>(samples.size())) << " ms"
            << " p50=" << percentile(samples, 50) << " ms"
            << " p95=" << percentile(samples, 95) << " ms"
            << " p99=" << percentile(samples, 99) << " ms"
            << " max=" << *mx << " ms\n";
}

int run_throughput(mdfs::Client& client, int size_kb, int files) {
  client.mkdir("/bench");
  std::string payload(static_cast<size_t>(size_kb) * 1024, 'x');
  auto t0 = Clock::now();
  for (int i = 0; i < files; ++i) {
    auto st = client.put_bytes("/bench/file" + std::to_string(i), payload);
    if (st != mdfs::Status::Ok) {
      std::cerr << "put failed: " << mdfs::status_name(st) << "\n";
      return 1;
    }
  }
  double wms = ms_since(t0);
  auto t1 = Clock::now();
  for (int i = 0; i < files; ++i) {
    std::string out;
    auto st = client.get_bytes("/bench/file" + std::to_string(i), out);
    if (st != mdfs::Status::Ok || out.size() != payload.size()) {
      std::cerr << "get failed\n";
      return 1;
    }
  }
  double rms = ms_since(t1);
  double mb = (static_cast<double>(size_kb) * files) / 1024.0;
  std::cout << "throughput write " << files << " files, " << mb << " MiB in " << wms << " ms ("
            << (wms > 0 ? (mb * 1000.0 / wms) : 0) << " MiB/s)\n";
  std::cout << "throughput read  " << files << " files, " << mb << " MiB in " << rms << " ms ("
            << (rms > 0 ? (mb * 1000.0 / rms) : 0) << " MiB/s)\n";
  return 0;
}

int run_latency(mdfs::Client& client, int size_kb, int ops) {
  client.mkdir("/lat");
  std::string payload(static_cast<size_t>(size_kb) * 1024, 'y');
  std::vector<double> writes;
  std::vector<double> reads;
  writes.reserve(static_cast<size_t>(ops));
  reads.reserve(static_cast<size_t>(ops));
  for (int i = 0; i < ops; ++i) {
    std::string path = "/lat/op" + std::to_string(i);
    auto t0 = Clock::now();
    auto st = client.put_bytes(path, payload);
    writes.push_back(ms_since(t0));
    if (st != mdfs::Status::Ok) {
      std::cerr << "latency put failed: " << mdfs::status_name(st) << "\n";
      return 1;
    }
    std::string out;
    auto t1 = Clock::now();
    st = client.get_bytes(path, out);
    reads.push_back(ms_since(t1));
    if (st != mdfs::Status::Ok || out != payload) {
      std::cerr << "latency get failed\n";
      return 1;
    }
  }
  print_latency("latency write", writes);
  print_latency("latency read ", reads);
  return 0;
}

int run_concurrent(mdfs::ClientConfig cfg, int size_kb, int files, int clients) {
  mdfs::Client setup(cfg);
  setup.mkdir("/conc");
  std::string payload(static_cast<size_t>(size_kb) * 1024, 'z');
  std::atomic<int> failures{0};
  auto t0 = Clock::now();
  std::vector<std::thread> threads;
  int per = std::max(1, files / clients);
  for (int c = 0; c < clients; ++c) {
    threads.emplace_back([&, c] {
      mdfs::Client client(cfg);
      for (int i = 0; i < per; ++i) {
        std::string path = "/conc/c" + std::to_string(c) + "_" + std::to_string(i);
        if (client.put_bytes(path, payload) != mdfs::Status::Ok) {
          failures.fetch_add(1);
          return;
        }
        std::string out;
        if (client.get_bytes(path, out) != mdfs::Status::Ok || out.size() != payload.size()) {
          failures.fetch_add(1);
          return;
        }
      }
    });
  }
  for (auto& t : threads) {
    t.join();
  }
  double elapsed = ms_since(t0);
  int ops = clients * per * 2;
  double mb = (static_cast<double>(size_kb) * clients * per * 2) / 1024.0;
  std::cout << "concurrent clients=" << clients << " ops=" << ops << " " << mb << " MiB in "
            << elapsed << " ms (" << (elapsed > 0 ? (mb * 1000.0 / elapsed) : 0) << " MiB/s, "
            << (elapsed > 0 ? (ops * 1000.0 / elapsed) : 0) << " ops/s)\n";
  return failures.load() == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  mdfs::ClientConfig cfg;
  std::string mode = "all";
  int size_kb = 1024;
  int files = 8;
  int ops = 20;
  int clients = 8;
  int latency_kb = 4;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "--master" && i + 1 < argc) {
      mdfs::parse_host_port(argv[++i], cfg.master_host, cfg.master_port);
    } else if (a == "--mode" && i + 1 < argc) {
      mode = argv[++i];
    } else if (a == "--size-kb" && i + 1 < argc) {
      size_kb = std::stoi(argv[++i]);
    } else if (a == "--files" && i + 1 < argc) {
      files = std::stoi(argv[++i]);
    } else if (a == "--ops" && i + 1 < argc) {
      ops = std::stoi(argv[++i]);
    } else if (a == "--clients" && i + 1 < argc) {
      clients = std::stoi(argv[++i]);
    } else if (a == "--latency-kb" && i + 1 < argc) {
      latency_kb = std::stoi(argv[++i]);
    } else if (a == "--help") {
      std::cout << "mdfs-bench [--master HOST:PORT] [--mode throughput|latency|concurrent|all]\n"
                << "           [--size-kb N] [--files N] [--ops N] [--clients N] [--latency-kb N]\n";
      return 0;
    }
  }

  mdfs::Client client(cfg);
  int rc = 0;
  if (mode == "throughput" || mode == "all") {
    rc |= run_throughput(client, size_kb, files);
  }
  if (mode == "latency" || mode == "all") {
    rc |= run_latency(client, latency_kb, ops);
  }
  if (mode == "concurrent" || mode == "all") {
    rc |= run_concurrent(cfg, std::min(size_kb, 64), files, clients);
  }
  return rc;
}
