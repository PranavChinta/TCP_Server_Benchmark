#include <poll.h>
#include <sys/socket.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include "check.hpp"
#include "tcpbench/io.hpp"
#include "tcpbench/protocol.hpp"
#include "tcpbench/server_common.hpp"
#include "tcpbench/thread_pool.hpp"

using namespace tcpbench;

namespace {

constexpr auto kSettle = std::chrono::milliseconds(200);

struct Pair {
  UniqueFd client, server;
  Pair() {
    int fds[2];
    CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    client.reset(fds[0]);
    server.reset(fds[1]);
  }
};

std::string frame(const std::string& payload) {
  const Header header =
      encode_length(static_cast<std::uint32_t>(payload.size()));
  return std::string(header.begin(), header.end()) + payload;
}

void send_frame(int fd, const std::string& payload) {
  const std::string bytes = frame(payload);
  CHECK(write_all(fd, bytes.data(), bytes.size()) == IoStatus::Ok);
}

void expect_echo(int fd, const std::string& payload) {
  std::string got(frame(payload).size(), '\0');
  CHECK(read_exact(fd, got.data(), got.size()) == IoStatus::Ok);
  CHECK(got == frame(payload));
}

bool readable_within(int fd, std::chrono::milliseconds timeout) {
  pollfd entry{fd, POLLIN, 0};
  return ::poll(&entry, 1, static_cast<int>(timeout.count())) > 0;
}

// In each test the pool is declared first, so the clients are closed before the
// pool's destructor waits for the workers.

void serves_clients_at_the_same_time() {
  ThreadPool pool(2, 4, run_session);
  Pair a, b;
  pool.submit(std::move(a.server));
  pool.submit(std::move(b.server));

  // Both connections stay open, so this needs two active workers.
  for (int i = 0; i < 100; ++i) {
    send_frame(a.client.get(), "a");
    send_frame(b.client.get(), "b");
    expect_echo(b.client.get(), "b");
    expect_echo(a.client.get(), "a");
  }
}

void extra_client_waits_for_a_free_worker() {
  ThreadPool pool(1, 4, run_session);
  Pair a, b;
  pool.submit(std::move(a.server));
  send_frame(a.client.get(), "a");
  expect_echo(a.client.get(), "a");

  pool.submit(std::move(b.server));
  send_frame(b.client.get(), "b");
  CHECK(!readable_within(b.client.get(), kSettle));

  a.client.reset();  // frees the only worker
  expect_echo(b.client.get(), "b");
}

void full_queue_blocks_submit() {
  ThreadPool pool(1, 1, run_session);
  Pair a, b, c;
  pool.submit(std::move(a.server));
  send_frame(a.client.get(), "a");
  expect_echo(a.client.get(), "a");  // the worker is now busy with `a`
  pool.submit(std::move(b.server));  // fills the queue

  std::atomic<bool> submitted{false};
  std::thread submitter([&] {
    pool.submit(std::move(c.server));
    submitted = true;
  });
  std::this_thread::sleep_for(kSettle);
  CHECK(!submitted);

  a.client.reset();  // the worker takes `b`, which makes room for `c`
  submitter.join();
  CHECK(submitted);

  b.client.reset();
  send_frame(c.client.get(), "c");
  expect_echo(c.client.get(), "c");
  c.client.reset();
}

void destructor_closes_queued_connections() {
  auto pool = std::make_unique<ThreadPool>(1, 4, run_session);
  Pair a, b;
  pool->submit(std::move(a.server));
  send_frame(a.client.get(), "a");
  expect_echo(a.client.get(), "a");
  pool->submit(std::move(b.server));

  std::thread destroyer([&] { pool.reset(); });
  std::this_thread::sleep_for(kSettle);
  a.client.reset();  // lets the active session finish
  destroyer.join();

  char byte;
  CHECK(read_exact(b.client.get(), &byte, 1) == IoStatus::Eof);
}

}  // namespace

int main() {
  serves_clients_at_the_same_time();
  extra_client_waits_for_a_free_worker();
  full_queue_blocks_submit();
  destructor_closes_queued_connections();
  return 0;
}
