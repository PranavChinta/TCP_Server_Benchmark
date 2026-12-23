#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "tcpbench/unique_fd.hpp"

// Setup code shared by every server.
namespace tcpbench {

struct ServerOptions {
  const char* host = "127.0.0.1";
  std::uint16_t port = 9000;
};

// Applies --host or --port. Returns false for any other flag or a bad value.
bool parse_common_flag(std::string_view flag, const char* value,
                       ServerOptions& options);

// Parses a whole number from 1 to 10000.
bool parse_count(const char* text, std::size_t& count);

// Returns a listening socket, or an invalid UniqueFd after printing why.
UniqueFd make_listener(const ServerOptions& options);

// Sends small replies immediately (disables Nagle's algorithm).
void set_nodelay(int fd);

// Waits for the next client and sets TCP_NODELAY on it. Returns an invalid
// UniqueFd only if the listener itself has failed.
UniqueFd accept_client(int listener);

// Serves one client until it disconnects and logs why. Never throws, so it is
// safe to call at the top of a thread.
void run_session(int fd) noexcept;

}  // namespace tcpbench
