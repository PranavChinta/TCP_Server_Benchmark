// Stage 1: blocking echo server that serves one client at a time.

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>

#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <system_error>

#include "tcpbench/echo_session.hpp"
#include "tcpbench/unique_fd.hpp"

namespace {

using tcpbench::UniqueFd;

struct Options {
  const char* host = "127.0.0.1";
  std::uint16_t port = 9000;
};

bool parse_port(const char* text, std::uint16_t& port) {
  const char* end = text + std::strlen(text);
  const auto result = std::from_chars(text, end, port);  // rejects > 65535
  return result.ec == std::errc() && result.ptr == end && port != 0;
}

bool parse_options(int argc, char** argv, Options& options) {
  for (int i = 1; i < argc; i += 2) {
    if (i + 1 >= argc) return false;  // every flag needs a value
    const std::string_view flag = argv[i];
    if (flag == "--host") {
      options.host = argv[i + 1];
    } else if (flag == "--port") {
      if (!parse_port(argv[i + 1], options.port)) return false;
    } else {
      return false;
    }
  }
  return true;
}

// Returns an invalid UniqueFd (after printing the reason) on failure.
UniqueFd make_listener(const Options& options) {
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(options.port);
  if (::inet_pton(AF_INET, options.host, &address.sin_addr) != 1) {
    std::fprintf(stderr, "invalid IPv4 address: %s\n", options.host);
    return UniqueFd();
  }

  UniqueFd fd(::socket(AF_INET, SOCK_STREAM, 0));
  if (!fd.valid()) {
    std::perror("socket");
    return UniqueFd();
  }

  // Must be set before bind().
  const int on = 1;
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) < 0) {
    std::perror("setsockopt(SO_REUSEADDR)");
    return UniqueFd();
  }

  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&address),
             sizeof address) < 0) {
    std::perror("bind");
    return UniqueFd();
  }
  if (::listen(fd.get(), SOMAXCONN) < 0) {
    std::perror("listen");
    return UniqueFd();
  }
  return fd;
}

}  // namespace

int main(int argc, char** argv) {
  Options options;
  if (!parse_options(argc, argv, options)) {
    std::fprintf(stderr, "usage: %s [--host IPv4] [--port 1-65535]\n", argv[0]);
    return 2;
  }

  const UniqueFd listener = make_listener(options);
  if (!listener.valid()) return 1;
  std::fprintf(stderr, "listening on %s:%u\n", options.host,
               static_cast<unsigned>(options.port));

  while (true) {
    const UniqueFd client(::accept(listener.get(), nullptr, nullptr));
    if (!client.valid()) {
      // These affect only the pending connection, not the listener.
      if (errno == EINTR || errno == ECONNABORTED || errno == EPROTO) continue;
      std::perror("accept");
      return 1;
    }

    // Send small replies immediately (disables Nagle's algorithm).
    const int on = 1;
    if (::setsockopt(client.get(), IPPROTO_TCP, TCP_NODELAY, &on, sizeof on) <
        0) {
      std::perror("setsockopt(TCP_NODELAY)");
    }

    const tcpbench::SessionEnd end = tcpbench::serve_client(client.get());
    std::fprintf(stderr, "session ended: %s\n", tcpbench::to_string(end));
  }  // `client` is closed here, at the end of each iteration
}
