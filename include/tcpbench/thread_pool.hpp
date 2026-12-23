#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "tcpbench/unique_fd.hpp"

namespace tcpbench {

// A fixed set of worker threads fed by a bounded queue of connections.
// A worker stays with one connection until the handler returns.
class ThreadPool {
 public:
  using Handler = std::function<void(int fd)>;  // must not throw

  ThreadPool(std::size_t threads, std::size_t queue_capacity, Handler handler);

  // Closes queued connections, then waits for active handlers to return.
  ~ThreadPool();

  ThreadPool(const ThreadPool&) = delete;
  ThreadPool& operator=(const ThreadPool&) = delete;

  // Queues a connection. Blocks while the queue is full.
  void submit(UniqueFd client);

 private:
  void work();
  void stop();

  const std::size_t capacity_;
  const Handler handler_;

  std::mutex mutex_;  // guards queue_ and stopping_
  std::condition_variable not_empty_;
  std::condition_variable not_full_;
  std::deque<UniqueFd> queue_;
  bool stopping_ = false;

  std::vector<std::thread> workers_;
};

}  // namespace tcpbench
