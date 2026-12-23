#include "tcpbench/io.hpp"

#include <sys/socket.h>
#include <sys/types.h>

#include <cerrno>

namespace tcpbench {

IoStatus read_exact(int fd, void* buffer, std::size_t size) {
  char* out = static_cast<char*>(buffer);
  std::size_t done = 0;
  while (done < size) {
    const ssize_t n = ::recv(fd, out + done, size - done, 0);
    if (n > 0) {
      done += static_cast<std::size_t>(n);
    } else if (n == 0) {
      return done == 0 ? IoStatus::Eof : IoStatus::Truncated;
    } else if (errno != EINTR) {
      return IoStatus::Error;
    }
  }
  return IoStatus::Ok;
}

IoStatus write_all(int fd, const void* buffer, std::size_t size) {
  const char* in = static_cast<const char*>(buffer);
  std::size_t done = 0;
  while (done < size) {
    // MSG_NOSIGNAL: report a closed peer as EPIPE instead of raising SIGPIPE.
    const ssize_t n = ::send(fd, in + done, size - done, MSG_NOSIGNAL);
    if (n >= 0) {
      done += static_cast<std::size_t>(n);
    } else if (errno != EINTR) {
      return IoStatus::Error;
    }
  }
  return IoStatus::Ok;
}

}  // namespace tcpbench
