#include "tcpbench/thread_pool.hpp"

#include <utility>

namespace tcpbench {

ThreadPool::ThreadPool(std::size_t threads, std::size_t queue_capacity,
                       Handler handler)
    : capacity_(queue_capacity), handler_(std::move(handler)) {
  try {
    for (std::size_t i = 0; i < threads; ++i) {
      workers_.emplace_back([this] { work(); });
    }
  } catch (...) {
    stop();  // the destructor will not run, so join the threads started so far
    throw;
  }
}

ThreadPool::~ThreadPool() { stop(); }

void ThreadPool::submit(UniqueFd client) {
  {
    std::unique_lock<std::mutex> lock(mutex_);
    // wait() releases the lock while asleep and rechecks on every wake-up.
    not_full_.wait(lock, [this] { return queue_.size() < capacity_; });
    queue_.push_back(std::move(client));
  }
  not_empty_.notify_one();
}

void ThreadPool::work() {
  while (true) {
    UniqueFd client;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      not_empty_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
      if (stopping_) return;
      client = std::move(queue_.front());
      queue_.pop_front();
    }
    not_full_.notify_one();
    handler_(client.get());  // outside the lock, so other workers keep going
  }
}

void ThreadPool::stop() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stopping_ = true;
    queue_.clear();
  }
  not_empty_.notify_all();
  for (std::thread& worker : workers_) worker.join();
}

}  // namespace tcpbench
