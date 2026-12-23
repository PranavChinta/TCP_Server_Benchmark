#pragma once

namespace tcpbench {

// Why a client session ended.
enum class SessionEnd {
  ClientClosed,  // clean disconnect between frames
  Truncated,     // disconnect in the middle of a frame
  TooLarge,      // announced length exceeds kMaxPayload
  IoError        // recv or send failed
};

// Echoes frames on a connected blocking socket until the session ends.
// Does not close `fd`; the caller owns it.
SessionEnd serve_client(int fd);

const char* to_string(SessionEnd end);

}  // namespace tcpbench
