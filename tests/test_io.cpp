#include <sys/socket.h>

#include <chrono>
#include <string>
#include <thread>

#include "check.hpp"
#include "tcpbench/io.hpp"
#include "tcpbench/unique_fd.hpp"

using namespace tcpbench;

namespace {

// Two connected stream sockets in this process; no network needed.
struct Pair {
  UniqueFd a, b;
  Pair() {
    int fds[2];
    CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    a.reset(fds[0]);
    b.reset(fds[1]);
  }
};

void reassembles_small_pieces() {
  Pair pair;
  const std::string message = "hello";
  std::thread writer([&] {
    for (char c : message) {
      CHECK(write_all(pair.a.get(), &c, 1) == IoStatus::Ok);
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
  });
  std::string got(message.size(), '\0');
  CHECK(read_exact(pair.b.get(), got.data(), got.size()) == IoStatus::Ok);
  CHECK(got == message);
  writer.join();
}

void reports_eof_and_truncation() {
  char buffer[4];
  {
    Pair pair;
    pair.a.reset();
    CHECK(read_exact(pair.b.get(), buffer, sizeof buffer) == IoStatus::Eof);
  }
  {
    Pair pair;
    CHECK(write_all(pair.a.get(), "ab", 2) == IoStatus::Ok);
    pair.a.reset();
    CHECK(read_exact(pair.b.get(), buffer, sizeof buffer) ==
          IoStatus::Truncated);
  }
}

// Much larger than the socket buffer, so the writer has to wait for the reader.
void transfers_large_buffer() {
  Pair pair;
  const std::string sent(4u << 20, 'x');
  std::thread writer([&] {
    CHECK(write_all(pair.a.get(), sent.data(), sent.size()) == IoStatus::Ok);
  });
  std::string got(sent.size(), '\0');
  CHECK(read_exact(pair.b.get(), got.data(), got.size()) == IoStatus::Ok);
  CHECK(got == sent);
  writer.join();
}

// Without MSG_NOSIGNAL this would kill the test with SIGPIPE.
void write_to_closed_peer_is_an_error() {
  Pair pair;
  pair.b.reset();
  CHECK(write_all(pair.a.get(), "x", 1) == IoStatus::Error);
}

}  // namespace

int main() {
  reassembles_small_pieces();
  reports_eof_and_truncation();
  transfers_large_buffer();
  write_to_closed_peer_is_an_error();
  return 0;
}
