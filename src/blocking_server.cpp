// Stage 1: blocking echo server that serves one client at a time.

#include <cstdio>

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

  while (true) {
    const UniqueFd client = accept_client(listener.get());
    if (!client.valid()) return 1;
    run_session(client.get());
  }  // `client` is closed here, at the end of each iteration
}
