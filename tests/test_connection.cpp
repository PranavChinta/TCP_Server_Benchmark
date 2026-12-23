#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "check.hpp"
#include "tcpbench/connection.hpp"
#include "tcpbench/event_loop.hpp"
#include "tcpbench/io.hpp"
#include "tcpbench/server_common.hpp"

using namespace tcpbench;

namespace {

std::string header_for(std::uint32_t length) {
  const Header header = encode_length(length);
  return std::string(header.begin(), header.end());
}

std::string frame(const std::string& payload) {
  return header_for(static_cast<std::uint32_t>(payload.size())) + payload;
}

void send_bytes(int fd, const std::string& bytes) {
  CHECK(write_all(fd, bytes.data(), bytes.size()) == IoStatus::Ok);
}

void expect_bytes(int fd, const std::string& expected) {
  std::string got(expected.size(), '\0');
  CHECK(read_exact(fd, got.data(), got.size()) == IoStatus::Ok);
  CHECK(got == expected);
}

// ---- Connection on its own -------------------------------------------------

struct Pair {
  UniqueFd client;
  std::unique_ptr<Connection> server;
  int server_fd = -1;
  Pair() {
    int fds[2];
    CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    client.reset(fds[0]);
    server_fd = fds[1];
    CHECK(::fcntl(server_fd, F_SETFL, O_NONBLOCK) == 0);
    server = std::make_unique<Connection>(UniqueFd(server_fd));
  }
};

void resumes_after_single_bytes() {
  Pair pair;
  CHECK(pair.server->on_ready());  // nothing to read: must not block
  for (char byte : frame("hello")) {
    send_bytes(pair.client.get(), std::string(1, byte));
    CHECK(pair.server->on_ready());
  }
  expect_bytes(pair.client.get(), frame("hello"));
}

// epoll would not report the second frame again, so one call must answer both.
void answers_all_buffered_frames() {
  Pair pair;
  send_bytes(pair.client.get(), frame("") + frame("two") + header_for(3) + "th");
  CHECK(pair.server->on_ready());
  expect_bytes(pair.client.get(), frame("") + frame("two"));
  send_bytes(pair.client.get(), "r");  // completes the third
  CHECK(pair.server->on_ready());
  expect_bytes(pair.client.get(), frame("thr"));
}

void stops_reading_until_reply_is_sent() {
  Pair pair;
  const std::string large = frame(std::string(kMaxPayload, 'z'));
  std::thread writer([&] { send_bytes(pair.client.get(), large); });
  while (!pair.server->wants_write()) CHECK(pair.server->on_ready());
  writer.join();

  // The client is not reading, so the reply is stuck. A second request must
  // stay unread in the socket.
  send_bytes(pair.client.get(), frame("next"));
  CHECK(pair.server->on_ready());
  CHECK(pair.server->wants_write());

  std::thread reader([&] { expect_bytes(pair.client.get(), large); });
  while (pair.server->wants_write()) {
    pollfd entry{pair.server_fd, POLLOUT, 0};
    CHECK(::poll(&entry, 1, 5000) == 1);
    CHECK(pair.server->on_ready());
  }
  reader.join();
  CHECK(pair.server->on_ready());
  expect_bytes(pair.client.get(), frame("next"));
}

SessionEnd end_after(const std::string& input) {
  Pair pair;
  send_bytes(pair.client.get(), input);
  CHECK(::shutdown(pair.client.get(), SHUT_WR) == 0);
  while (pair.server->on_ready()) {
  }
  return pair.server->end_reason();
}

// ---- The whole event loop, over real TCP -----------------------------------

std::uint16_t start_server() {
  ServerOptions options;
  options.port = 0;  // let the kernel pick a free port
  UniqueFd listener = make_listener(options);
  CHECK(listener.valid());
  sockaddr_in address{};
  socklen_t size = sizeof address;
  CHECK(::getsockname(listener.get(), reinterpret_cast<sockaddr*>(&address),
                      &size) == 0);
  // Runs until the test process exits.
  std::thread([fd = std::move(listener)] { run_event_loop(fd.get()); }).detach();
  return ntohs(address.sin_port);
}

UniqueFd connect_to(std::uint16_t port) {
  UniqueFd fd(::socket(AF_INET, SOCK_STREAM, 0));
  CHECK(fd.valid());
  const timeval timeout{5, 0};  // fail instead of hanging
  CHECK(::setsockopt(fd.get(), SOL_SOCKET, SO_RCVTIMEO, &timeout,
                     sizeof timeout) == 0);
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  CHECK(::connect(fd.get(), reinterpret_cast<const sockaddr*>(&address),
                  sizeof address) == 0);
  return fd;
}

void expect_echo(int fd, const std::string& payload) {
  send_bytes(fd, frame(payload));
  expect_bytes(fd, frame(payload));
}

void slow_clients_do_not_block_others() {
  const std::uint16_t port = start_server();

  const UniqueFd idle = connect_to(port);
  const UniqueFd half = connect_to(port);
  send_bytes(half.get(), header_for(10) + "abc");

  const UniqueFd not_reading = connect_to(port);
  const std::string large = frame(std::string(kMaxPayload, 'q'));
  std::thread writer([&] { send_bytes(not_reading.get(), large); });

  const UniqueFd active = connect_to(port);
  for (int i = 0; i < 100; ++i) expect_echo(active.get(), "ping");

  writer.join();
  expect_bytes(not_reading.get(), large);
  send_bytes(half.get(), "defghij");
  expect_bytes(half.get(), frame("abcdefghij"));
}

// Shorter messages after longer ones must not carry leftover bytes.
void sizes_can_shrink_and_grow() {
  const std::uint16_t port = start_server();
  const UniqueFd client = connect_to(port);
  for (std::size_t size : {50000u, 2u, 0u, 300u, 80000u, 1u}) {
    expect_echo(client.get(), std::string(size, static_cast<char>('a' + size % 26)));
  }
}

// A client may send many requests before reading any reply.
void answers_requests_sent_together() {
  const std::uint16_t port = start_server();
  std::string many;
  for (int i = 0; i < 2000; ++i) many += frame("n" + std::to_string(i));
  {
    const UniqueFd client = connect_to(port);
    send_bytes(client.get(), many);
    expect_bytes(client.get(), many);
  }
  {
    // The first reply gets stuck because the client is not reading yet.
    const UniqueFd client = connect_to(port);
    const std::string input = frame(std::string(kMaxPayload, 'b')) + many +
                              frame(std::string(kMaxPayload, 'c')) + many;
    std::thread writer([&] { send_bytes(client.get(), input); });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    expect_bytes(client.get(), input);
    writer.join();
  }
  {
    // A bad length right behind a good frame must still close the connection.
    const UniqueFd client = connect_to(port);
    send_bytes(client.get(), frame("ok") + header_for(kMaxPayload + 1));
    expect_bytes(client.get(), frame("ok"));
    char byte;
    CHECK(read_exact(client.get(), &byte, 1) == IoStatus::Eof);
  }
}

void handles_sizes_around_the_read_buffer() {
  const std::uint16_t port = start_server();
  const UniqueFd client = connect_to(port);
  const std::size_t capacity = ReadBuffer::kCapacity;
  for (std::size_t size = capacity - 6; size <= capacity + 6; ++size) {
    expect_echo(client.get(), std::string(size, 'e'));
    expect_echo(client.get(), "small");
  }
}

void survives_many_clients_and_disconnects() {
  const std::uint16_t port = start_server();
  {
    const UniqueFd quitter = connect_to(port);
    send_bytes(quitter.get(), header_for(100) + "partial");
  }
  std::vector<UniqueFd> clients;
  for (int i = 0; i < 100; ++i) clients.push_back(connect_to(port));
  for (const UniqueFd& client : clients) {
    send_bytes(client.get(), frame("many"));
  }
  for (const UniqueFd& client : clients) {
    expect_bytes(client.get(), frame("many"));
  }
}

}  // namespace

int main() {
  resumes_after_single_bytes();
  answers_all_buffered_frames();
  stops_reading_until_reply_is_sent();
  CHECK(end_after("") == SessionEnd::ClientClosed);
  CHECK(end_after(std::string(2, '\0')) == SessionEnd::Truncated);
  CHECK(end_after(header_for(5) + "ab") == SessionEnd::Truncated);
  CHECK(end_after(header_for(kMaxPayload + 1)) == SessionEnd::TooLarge);
  slow_clients_do_not_block_others();
  sizes_can_shrink_and_grow();
  answers_requests_sent_together();
  handles_sizes_around_the_read_buffer();
  survives_many_clients_and_disconnects();
  return 0;
}
