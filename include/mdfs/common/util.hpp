#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mdfs {

uint64_t now_ms();
std::string trim(const std::string& s);
bool starts_with(const std::string& s, const std::string& prefix);
std::vector<std::string> split(const std::string& s, char delim);
std::string join_path(const std::string& a, const std::string& b);
std::string normalize_path(const std::string& path);
std::string parent_path(const std::string& path);
std::string basename(const std::string& path);
bool ensure_dir(const std::string& path);
bool file_exists(const std::string& path);
bool read_file(const std::string& path, std::string& out);
bool write_file_atomic(const std::string& path, const std::string& data);
std::string hex_encode(const void* data, size_t len);
uint16_t parse_port(const std::string& s, uint16_t fallback);
bool parse_host_port(const std::string& s, std::string& host, uint16_t& port);
std::string random_token(size_t nbytes = 8);

}  // namespace mdfs
