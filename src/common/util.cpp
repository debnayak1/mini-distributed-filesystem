#include "mdfs/common/util.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <random>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace mdfs {

uint64_t now_ms() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

std::string trim(const std::string& s) {
  size_t b = 0;
  while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\n' || s[b] == '\r')) {
    ++b;
  }
  size_t e = s.size();
  while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\n' || s[e - 1] == '\r')) {
    --e;
  }
  return s.substr(b, e - b);
}

bool starts_with(const std::string& s, const std::string& prefix) {
  return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

std::vector<std::string> split(const std::string& s, char delim) {
  std::vector<std::string> out;
  std::string cur;
  for (char c : s) {
    if (c == delim) {
      out.push_back(cur);
      cur.clear();
    } else {
      cur.push_back(c);
    }
  }
  out.push_back(cur);
  return out;
}

std::string join_path(const std::string& a, const std::string& b) {
  if (a.empty()) {
    return b;
  }
  if (b.empty()) {
    return a;
  }
  if (a.back() == '/') {
    return a + (b.front() == '/' ? b.substr(1) : b);
  }
  return a + "/" + (b.front() == '/' ? b.substr(1) : b);
}

std::string normalize_path(const std::string& path) {
  if (path.empty()) {
    return "/";
  }
  std::vector<std::string> parts;
  std::string cur;
  std::string p = path[0] == '/' ? path : "/" + path;
  for (size_t i = 0; i <= p.size(); ++i) {
    if (i == p.size() || p[i] == '/') {
      if (cur == "..") {
        if (!parts.empty()) {
          parts.pop_back();
        }
      } else if (!cur.empty() && cur != ".") {
        parts.push_back(cur);
      }
      cur.clear();
    } else {
      cur.push_back(p[i]);
    }
  }
  if (parts.empty()) {
    return "/";
  }
  std::string out;
  for (const auto& part : parts) {
    out += "/";
    out += part;
  }
  return out;
}

std::string parent_path(const std::string& path) {
  std::string n = normalize_path(path);
  if (n == "/") {
    return "/";
  }
  auto pos = n.find_last_of('/');
  if (pos == 0) {
    return "/";
  }
  return n.substr(0, pos);
}

std::string basename(const std::string& path) {
  std::string n = normalize_path(path);
  if (n == "/") {
    return "/";
  }
  auto pos = n.find_last_of('/');
  return n.substr(pos + 1);
}

bool ensure_dir(const std::string& path) {
  if (path.empty()) {
    return false;
  }
  std::string cur;
  std::string p = path;
  if (p[0] == '/') {
    cur = "/";
  }
  for (const auto& part : split(p, '/')) {
    if (part.empty()) {
      continue;
    }
    if (!cur.empty() && cur.back() != '/') {
      cur += "/";
    }
    cur += part;
    struct stat st {};
    if (stat(cur.c_str(), &st) == 0) {
      if (!S_ISDIR(st.st_mode)) {
        return false;
      }
      continue;
    }
    if (mkdir(cur.c_str(), 0755) != 0) {
      if (stat(cur.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
        return false;
      }
    }
  }
  return true;
}

bool file_exists(const std::string& path) {
  struct stat st {};
  return stat(path.c_str(), &st) == 0;
}

bool read_file(const std::string& path, std::string& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return false;
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  out = ss.str();
  return true;
}

bool write_file_atomic(const std::string& path, const std::string& data) {
  std::string tmp = path + ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) {
      return false;
    }
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.flush();
    if (!out) {
      return false;
    }
  }
  if (rename(tmp.c_str(), path.c_str()) != 0) {
    unlink(tmp.c_str());
    return false;
  }
  return true;
}

std::string hex_encode(const void* data, size_t len) {
  static const char* kHex = "0123456789abcdef";
  const auto* p = static_cast<const uint8_t*>(data);
  std::string out;
  out.resize(len * 2);
  for (size_t i = 0; i < len; ++i) {
    out[i * 2] = kHex[p[i] >> 4];
    out[i * 2 + 1] = kHex[p[i] & 0xf];
  }
  return out;
}

uint16_t parse_port(const std::string& s, uint16_t fallback) {
  if (s.empty()) {
    return fallback;
  }
  char* end = nullptr;
  long v = std::strtol(s.c_str(), &end, 10);
  if (end == s.c_str() || v <= 0 || v > 65535) {
    return fallback;
  }
  return static_cast<uint16_t>(v);
}

bool parse_host_port(const std::string& s, std::string& host, uint16_t& port) {
  auto pos = s.rfind(':');
  if (pos == std::string::npos) {
    return false;
  }
  host = s.substr(0, pos);
  port = parse_port(s.substr(pos + 1), 0);
  return !host.empty() && port != 0;
}

std::string random_token(size_t nbytes) {
  std::random_device rd;
  std::mt19937 gen(rd());
  std::uniform_int_distribution<int> dist(0, 255);
  std::string raw(nbytes, '\0');
  for (size_t i = 0; i < nbytes; ++i) {
    raw[i] = static_cast<char>(dist(gen));
  }
  return hex_encode(raw.data(), raw.size());
}

}  // namespace mdfs
