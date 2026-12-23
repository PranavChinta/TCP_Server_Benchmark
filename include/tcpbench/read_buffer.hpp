#pragma once

#include <sys/types.h>

#include <array>
#include <cstddef>

namespace tcpbench {

// A small fixed buffer in front of recv(). Asking the kernel for more than the
// caller needs lets one system call fetch a header and its payload together.
class ReadBuffer {
 public:
  static constexpr std::size_t kCapacity = 8 * 1024;

  // Works like recv(): returns bytes read, 0 at end of stream, or -1 with errno.
  // Calls recv() at most once, and only if no bytes are already buffered.
  ssize_t read(int fd, void* out, std::size_t size);

  // True if the buffered bytes can be handled without another recv(): they
  // start with a complete frame, or with a length that must be rejected.
  bool has_frame() const;

 private:
  std::array<unsigned char, kCapacity> bytes_;
  std::size_t begin_ = 0;  // unread bytes are [begin_, end_)
  std::size_t end_ = 0;
};

}  // namespace tcpbench
