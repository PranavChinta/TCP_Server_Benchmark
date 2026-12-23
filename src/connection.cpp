#include "tcpbench/connection.hpp"

#include <sys/socket.h>
#include <sys/types.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>

namespace tcpbench {

bool Connection::on_ready() {
  bool ok = sending_ ? send_frame() : receive_frame();
  // epoll cannot see bytes we have already read, so frames waiting in our own
  // buffer must be handled now. Stops if a reply gets stuck (backpressure).
  while (ok && !sending_ && input_.has_frame()) ok = receive_frame();
  return ok;
}

bool Connection::receive_frame() {
  while (true) {
    const bool in_header = frame_.empty();
    unsigned char* target = in_header ? header_.data() : frame_.data();
    const std::size_t size = in_header ? header_.size() : frame_.size();

    if (done_ < size) {
      const ssize_t n = input_.read(fd_.get(), target + done_, size - done_);
      if (n > 0) {
        done_ += static_cast<std::size_t>(n);
      } else if (n == 0) {
        const bool between_frames = in_header && done_ == 0;
        return finish(between_frames ? SessionEnd::ClientClosed
                                     : SessionEnd::Truncated);
      } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
        return true;  // nothing more yet
      } else if (errno != EINTR) {
        return finish(SessionEnd::IoError);
      }
    } else if (in_header) {
      // Check the length before allocating: it comes from an untrusted peer.
      const std::uint32_t length = decode_length(header_);
      if (length > kMaxPayload) return finish(SessionEnd::TooLarge);
      frame_.resize(kHeaderSize + length);
      std::copy(header_.begin(), header_.end(), frame_.begin());
    } else {
      sending_ = true;
      done_ = 0;
      return send_frame();  // usually succeeds without waiting
    }
  }
}

bool Connection::send_frame() {
  while (done_ < frame_.size()) {
    const ssize_t n = ::send(fd_.get(), frame_.data() + done_,
                             frame_.size() - done_, MSG_NOSIGNAL);
    if (n >= 0) {
      done_ += static_cast<std::size_t>(n);
    } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
      return true;  // send buffer full; continue when writable
    } else if (errno != EINTR) {
      return finish(SessionEnd::IoError);
    }
  }
  // Free the memory, like the Stage 1-2 servers, which allocate per message.
  std::vector<unsigned char>().swap(frame_);
  done_ = 0;
  sending_ = false;
  return true;
}

bool Connection::finish(SessionEnd reason) {
  end_ = reason;
  return false;
}

}  // namespace tcpbench
