#pragma once

#include "mdfs/common/types.hpp"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace mdfs {

class BufferWriter {
 public:
  void u8(uint8_t v);
  void u16(uint16_t v);
  void u32(uint32_t v);
  void u64(uint64_t v);
  void boolean(bool v);
  void str(const std::string& s);
  void bytes(const void* data, size_t len);
  void bytes(const std::string& s);

  const std::vector<uint8_t>& data() const { return buf_; }
  std::vector<uint8_t> take() { return std::move(buf_); }
  size_t size() const { return buf_.size(); }

 private:
  std::vector<uint8_t> buf_;
};

class BufferReader {
 public:
  BufferReader(const uint8_t* data, size_t len) : data_(data), len_(len) {}
  explicit BufferReader(const std::vector<uint8_t>& v)
      : data_(v.data()), len_(v.size()) {}

  uint8_t u8();
  uint16_t u16();
  uint32_t u32();
  uint64_t u64();
  bool boolean();
  std::string str();
  std::string bytes(size_t n);
  void skip(size_t n);

  size_t remaining() const { return len_ - pos_; }
  bool empty() const { return pos_ >= len_; }

 private:
  void need(size_t n) const;

  const uint8_t* data_;
  size_t len_;
  size_t pos_ = 0;
};

class ProtocolError : public std::runtime_error {
 public:
  explicit ProtocolError(const std::string& msg) : std::runtime_error(msg) {}
};

}  // namespace mdfs
