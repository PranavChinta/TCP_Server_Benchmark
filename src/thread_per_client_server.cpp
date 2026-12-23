// Stage 2: blocking echo server with one thread per client.

#include <cstdio>
#include <exception>
#include <thread>
#include <utility>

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
    UniqueFd client = accept_client(listener.get());
    if (!client.valid()) return 1;

    try {
      // The thread takes ownership of the descriptor and closes it on exit.
      // Detached: nothing needs to wait for it.
      std::thread([client = std::move(client)] {
        run_session(client.get());
      }).detach();
    } catch (const std::exception& error) {
      // No thread available. The descriptor is closed, dropping this client.
      std::fprintf(stderr, "cannot start thread: %s\n", error.what());
    }
  }
}
