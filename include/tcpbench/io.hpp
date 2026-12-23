#pragma once

#include <cstddef>

namespace tcpbench {

enum class IoStatus {
  Ok,         // every requested byte was transferred
  Eof,        // peer closed before the first byte (read only)
  Truncated,  // peer closed after some, but not all, bytes (read only)
  Error       // system call failed; errno says why
};

// Reads exactly `size` bytes from a blocking socket.
IoStatus read_exact(int fd, void* buffer, std::size_t size);

// Writes exactly `size` bytes to a blocking socket.
IoStatus write_all(int fd, const void* buffer, std::size_t size);

}  // namespace tcpbench
