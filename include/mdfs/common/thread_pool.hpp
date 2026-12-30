#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

namespace mdfs {

class ThreadPool {
 public:
  explicit ThreadPool(int n);
  ~ThreadPool();

  void submit(std::function<void()> job);
  void stop();

 private:
  void worker();

  std::vector<std::thread> threads_;
  std::queue<std::function<void()>> jobs_;
  std::mutex mu_;
  std::condition_variable cv_;
  bool stopping_ = false;
};

}  // namespace mdfs
