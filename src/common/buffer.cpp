#include "mdfs/common/buffer.hpp"

namespace mdfs {

void BufferWriter::u8(uint8_t v) { buf_.push_back(v); }

void BufferWriter::u16(uint16_t v) {
  buf_.push_back(static_cast<uint8_t>(v & 0xff));
  buf_.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
}

void BufferWriter::u32(uint32_t v) {
  for (int i = 0; i < 4; ++i) {
    buf_.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xff));
  }
}

void BufferWriter::u64(uint64_t v) {
  for (int i = 0; i < 8; ++i) {
    buf_.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xff));
  }
}

void BufferWriter::boolean(bool v) { u8(v ? 1 : 0); }

void BufferWriter::str(const std::string& s) {
  u32(static_cast<uint32_t>(s.size()));
  bytes(s.data(), s.size());
}

void BufferWriter::bytes(const void* data, size_t len) {
  const auto* p = static_cast<const uint8_t*>(data);
  buf_.insert(buf_.end(), p, p + len);
}

void BufferWriter::bytes(const std::string& s) { bytes(s.data(), s.size()); }

void BufferReader::need(size_t n) const {
  if (pos_ + n > len_) {
    throw ProtocolError("truncated payload");
  }
}

uint8_t BufferReader::u8() {
  need(1);
  return data_[pos_++];
}

uint16_t BufferReader::u16() {
  need(2);
  uint16_t v = static_cast<uint16_t>(data_[pos_]) |
               (static_cast<uint16_t>(data_[pos_ + 1]) << 8);
  pos_ += 2;
  return v;
}

uint32_t BufferReader::u32() {
  need(4);
  uint32_t v = 0;
  for (int i = 0; i < 4; ++i) {
    v |= static_cast<uint32_t>(data_[pos_ + i]) << (8 * i);
  }
  pos_ += 4;
  return v;
}

uint64_t BufferReader::u64() {
  need(8);
  uint64_t v = 0;
  for (int i = 0; i < 8; ++i) {
    v |= static_cast<uint64_t>(data_[pos_ + i]) << (8 * i);
  }
  pos_ += 8;
  return v;
}

bool BufferReader::boolean() { return u8() != 0; }

std::string BufferReader::str() {
  uint32_t n = u32();
  return bytes(n);
}

std::string BufferReader::bytes(size_t n) {
  need(n);
  std::string s(reinterpret_cast<const char*>(data_ + pos_), n);
  pos_ += n;
  return s;
}

void BufferReader::skip(size_t n) {
  need(n);
  pos_ += n;
}

}  // namespace mdfs
