#include <sys/socket.h>

#include <cstdint>
#include <string>
#include <thread>

#include "check.hpp"
#include "tcpbench/echo_session.hpp"
#include "tcpbench/io.hpp"
#include "tcpbench/protocol.hpp"
#include "tcpbench/unique_fd.hpp"

using namespace tcpbench;

namespace {

std::string header_for(std::uint32_t length) {
  const Header header = encode_length(length);
  return std::string(header.begin(), header.end());
}

std::string frame(const std::string& payload) {
  return header_for(static_cast<std::uint32_t>(payload.size())) + payload;
}

// Sends `input` to a session, expects `reply`, half-closes, returns the result.
SessionEnd run_session(const std::string& input, const std::string& reply) {
  int fds[2];
  CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
  UniqueFd client(fds[0]);
  UniqueFd server(fds[1]);

  SessionEnd end = SessionEnd::IoError;
  std::thread session([&] { end = serve_client(server.get()); });

  CHECK(write_all(client.get(), input.data(), input.size()) == IoStatus::Ok);
  std::string got(reply.size(), '\0');
  CHECK(read_exact(client.get(), got.data(), got.size()) == IoStatus::Ok);
  CHECK(got == reply);

  CHECK(::shutdown(client.get(), SHUT_WR) == 0);  // "I am done sending"
  session.join();
  return end;
}

}  // namespace

int main() {
  // Several frames back to back, including an empty one.
  const std::string several = frame("one") + frame("") + frame("three");
  CHECK(run_session(several, several) == SessionEnd::ClientClosed);

  const std::string largest = frame(std::string(kMaxPayload, 'z'));
  CHECK(run_session(largest, largest) == SessionEnd::ClientClosed);

  // Shorter messages after longer ones must not carry leftover bytes.
  const std::string shrinking = frame(std::string(50000, 'a')) + frame("bc") +
                                frame("") + frame(std::string(300, 'd'));
  CHECK(run_session(shrinking, shrinking) == SessionEnd::ClientClosed);

  CHECK(run_session("", "") == SessionEnd::ClientClosed);
  CHECK(run_session(std::string(2, '\0'), "") == SessionEnd::Truncated);
  CHECK(run_session(header_for(5), "") == SessionEnd::Truncated);
  CHECK(run_session(header_for(5) + "ab", "") == SessionEnd::Truncated);
  CHECK(run_session(header_for(kMaxPayload + 1), "") == SessionEnd::TooLarge);
  return 0;
}
