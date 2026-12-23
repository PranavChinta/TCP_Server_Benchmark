// Stage 3: nonblocking echo server, one thread, using epoll.

#include <cstdio>

#include "tcpbench/event_loop.hpp"
#include "tcpbench/server_common.hpp"

int main(int argc, char** argv) {
  using namespace tcpbench;

  ServerOptions options;
  bool ok = argc % 2 == 1;  // every flag needs a value
  for (int i = 1; ok && i < argc; i += 2) {
    ok = parse_common_flag(argv[i], argv[i + 1], options);
  }
  if (!ok) {
    std::fprintf(stderr, "usage: %s [--host IPv4] [--port 1-65535]\n", argv[0]);
    return 2;
  }

  const UniqueFd listener = make_listener(options);
  if (!listener.valid()) return 1;
  run_event_loop(listener.get());
  return 1;  // the loop returns only on a fatal error
}
