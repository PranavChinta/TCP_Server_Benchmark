// Stage 2: blocking echo server with a fixed pool of worker threads.

#include <algorithm>
#include <cstdio>
#include <exception>
#include <string_view>
#include <thread>
#include <utility>

#include "tcpbench/server_common.hpp"
#include "tcpbench/thread_pool.hpp"

int main(int argc, char** argv) {
  using namespace tcpbench;

  ServerOptions options;
  // hardware_concurrency() may return 0 if the CPU count is unknown.
  std::size_t threads = std::max(1u, std::thread::hardware_concurrency());
  std::size_t queue_capacity = 64;

  bool ok = argc % 2 == 1;  // every flag needs a value
  for (int i = 1; ok && i < argc; i += 2) {
    const std::string_view flag = argv[i];
    if (flag == "--threads") {
      ok = parse_count(argv[i + 1], threads);
    } else if (flag == "--queue") {
      ok = parse_count(argv[i + 1], queue_capacity);
    } else {
      ok = parse_common_flag(flag, argv[i + 1], options);
    }
  }
  if (!ok) {
    std::fprintf(stderr,
                 "usage: %s [--host IPv4] [--port 1-65535] "
                 "[--threads 1-10000] [--queue 1-10000]\n",
                 argv[0]);
    return 2;
  }

  const UniqueFd listener = make_listener(options);
  if (!listener.valid()) return 1;

  try {
    ThreadPool pool(threads, queue_capacity, run_session);
    std::fprintf(stderr, "%zu workers, queue of %zu\n", threads,
                 queue_capacity);
    while (true) {
      UniqueFd client = accept_client(listener.get());
      if (!client.valid()) return 1;  // waits for active clients to finish
      pool.submit(std::move(client));
    }
  } catch (const std::exception& error) {
    std::fprintf(stderr, "thread pool: %s\n", error.what());
    return 1;
  }
}
