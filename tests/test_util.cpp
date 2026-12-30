#include "test_harness.hpp"

#include "mdfs/common/util.hpp"

TEST(normalize_paths) {
  CHECK_EQ(mdfs::normalize_path(""), std::string("/"));
  CHECK_EQ(mdfs::normalize_path("/"), std::string("/"));
  CHECK_EQ(mdfs::normalize_path("a/b"), std::string("/a/b"));
  CHECK_EQ(mdfs::normalize_path("/a/./b/../c"), std::string("/a/c"));
  CHECK_EQ(mdfs::parent_path("/a/b"), std::string("/a"));
  CHECK_EQ(mdfs::basename("/a/b"), std::string("b"));
}

TEST(parse_host_port) {
  std::string host;
  uint16_t port = 0;
  CHECK(mdfs::parse_host_port("127.0.0.1:9000", host, port));
  CHECK_EQ(host, std::string("127.0.0.1"));
  CHECK_EQ(port, 9000);
}
