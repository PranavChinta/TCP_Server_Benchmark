#include "tcpbench/echo_session.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

#include "tcpbench/io.hpp"
#include "tcpbench/protocol.hpp"

namespace tcpbench {

SessionEnd serve_client(int fd) {
  while (true) {
    Header header;
    switch (read_exact(fd, header.data(), header.size())) {
      case IoStatus::Ok: break;
      case IoStatus::Eof: return SessionEnd::ClientClosed;
      case IoStatus::Truncated: return SessionEnd::Truncated;
      case IoStatus::Error: return SessionEnd::IoError;
    }

    // Check the length before allocating: it comes from an untrusted peer.
    const std::uint32_t length = decode_length(header);
    if (length > kMaxPayload) return SessionEnd::TooLarge;

    // Header and payload share one buffer so the reply goes out in one send.
    std::vector<unsigned char> frame(kHeaderSize + length);
    std::copy(header.begin(), header.end(), frame.begin());

    switch (read_exact(fd, frame.data() + kHeaderSize, length)) {
      case IoStatus::Ok: break;
      case IoStatus::Eof:  // header arrived but no payload: still mid-frame
      case IoStatus::Truncated: return SessionEnd::Truncated;
      case IoStatus::Error: return SessionEnd::IoError;
    }

    if (write_all(fd, frame.data(), frame.size()) != IoStatus::Ok) {
      return SessionEnd::IoError;
    }
  }
}

const char* to_string(SessionEnd end) {
  switch (end) {
    case SessionEnd::ClientClosed: return "client closed";
    case SessionEnd::Truncated: return "truncated frame";
    case SessionEnd::TooLarge: return "frame too large";
    case SessionEnd::IoError: return "I/O error";
  }
  return "unknown";
}

}  // namespace tcpbench
