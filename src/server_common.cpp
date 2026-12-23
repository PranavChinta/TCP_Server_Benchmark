#include "tcpbench/server_common.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>

#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <exception>
#include <system_error>
#include <thread>

#include "tcpbench/echo_session.hpp"

namespace tcpbench {
namespace {

template <typename Number>
bool parse_number(const char* text, Number& number) {
  const char* end = text + std::strlen(text);
  const auto result = std::from_chars(text, end, number);  // rejects overflow
  return result.ec == std::errc() && result.ptr == end;
}

}  // namespace

bool parse_common_flag(std::string_view flag, const char* value,
                       ServerOptions& options) {
  if (flag == "--host") {
    options.host = value;
    return true;
  }
  if (flag == "--port") {
    return parse_number(value, options.port) && options.port != 0;
  }
  return false;
}

bool parse_count(const char* text, std::size_t& count) {
  return parse_number(text, count) && count >= 1 && count <= 10000;
}

UniqueFd make_listener(const ServerOptions& options) {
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
  std::fprintf(stderr, "listening on %s:%u\n", options.host,
               static_cast<unsigned>(options.port));
  return fd;
}

UniqueFd accept_client(int listener) {
  while (true) {
    UniqueFd client(::accept(listener, nullptr, nullptr));
    if (client.valid()) {
      // Send small replies immediately (disables Nagle's algorithm).
      const int on = 1;
      if (::setsockopt(client.get(), IPPROTO_TCP, TCP_NODELAY, &on,
                       sizeof on) < 0) {
        std::perror("setsockopt(TCP_NODELAY)");
      }
      return client;
    }

    // These affect only the pending connection, not the listener.
    if (errno == EINTR || errno == ECONNABORTED || errno == EPROTO) continue;

    std::perror("accept");
    // Out of descriptors or memory: the connection stays queued, so wait for
    // other clients to finish and try again.
    if (errno == EMFILE || errno == ENFILE || errno == ENOBUFS ||
        errno == ENOMEM) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      continue;
    }
    return UniqueFd();
  }
}

void run_session(int fd) noexcept {
  try {
    const SessionEnd end = serve_client(fd);
    std::fprintf(stderr, "session ended: %s\n", to_string(end));
  } catch (const std::exception& error) {  // e.g. out of memory
    std::fprintf(stderr, "session failed: %s\n", error.what());
  }
}

}  // namespace tcpbench
