#include "tcpbench/read_buffer.hpp"

#include <sys/socket.h>

#include <algorithm>
#include <cstdint>
#include <cstring>

#include "tcpbench/protocol.hpp"

namespace tcpbench {

ssize_t ReadBuffer::read(int fd, void* out, std::size_t size) {
  if (begin_ == end_) {
    // Large reads skip the buffer, which avoids copying the data twice.
    if (size >= kCapacity) return ::recv(fd, out, size, 0);

    const ssize_t n = ::recv(fd, bytes_.data(), bytes_.size(), 0);
    if (n <= 0) return n;
    begin_ = 0;
    end_ = static_cast<std::size_t>(n);
  }
  const std::size_t count = std::min(size, end_ - begin_);
  std::memcpy(out, bytes_.data() + begin_, count);
  begin_ += count;
  return static_cast<ssize_t>(count);
}

bool ReadBuffer::has_frame() const {
  const std::size_t available = end_ - begin_;
  if (available < kHeaderSize) return false;
  Header header;
  std::memcpy(header.data(), bytes_.data() + begin_, kHeaderSize);
  const std::uint32_t length = decode_length(header);
  return length > kMaxPayload || available - kHeaderSize >= length;
}

}  // namespace tcpbench
