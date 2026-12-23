#pragma once

namespace tcpbench {

// Serves every client of `listener` on the calling thread using epoll.
// Makes the listener nonblocking. Returns only if something fatal happens.
void run_event_loop(int listener);

}  // namespace tcpbench
