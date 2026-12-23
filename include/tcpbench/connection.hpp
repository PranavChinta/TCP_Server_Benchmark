#pragma once

#include <cstddef>
#include <vector>

#include "tcpbench/echo_session.hpp"
#include "tcpbench/protocol.hpp"
#include "tcpbench/read_buffer.hpp"
#include "tcpbench/unique_fd.hpp"

namespace tcpbench {

// One client on a nonblocking socket. It remembers how far it got, so it can
// stop whenever the socket is not ready and continue later.
//
// It is either receiving one frame or sending it back, never both. Not reading
// while a reply is unsent is the backpressure.
class Connection {
 public:
  explicit Connection(UniqueFd fd) : fd_(std::move(fd)) {}

  // Call when the socket is ready. Handles one frame, plus any complete frames
  // that arrived with it, without waiting. Returns false when the connection
  // should be closed.
  bool on_ready();

  // True: wait until writable. False: wait until readable.
  bool wants_write() const { return sending_; }

  // Why the connection ended, once on_ready() has returned false.
  SessionEnd end_reason() const { return end_; }

 private:
  bool receive_frame();
  bool send_frame();
  bool finish(SessionEnd reason);

  UniqueFd fd_;
  ReadBuffer input_;
  Header header_{};
  std::vector<unsigned char> frame_;  // empty until the header is complete
  std::size_t done_ = 0;              // bytes received or sent so far
  bool sending_ = false;
  SessionEnd end_ = SessionEnd::ClientClosed;
};

}  // namespace tcpbench
