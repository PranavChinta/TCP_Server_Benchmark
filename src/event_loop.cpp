#include "tcpbench/event_loop.hpp"

#include <fcntl.h>
#include <sys/epoll.h>
#include <sys/socket.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <exception>
#include <unordered_map>
#include <utility>

#include "tcpbench/connection.hpp"
#include "tcpbench/server_common.hpp"
#include "tcpbench/unique_fd.hpp"

namespace tcpbench {
namespace {

using Clock = std::chrono::steady_clock;
constexpr std::chrono::milliseconds kAcceptPause{100};

// Adds a descriptor to the watch list, or changes what we wait for on it.
bool watch(int epoll, int operation, int fd, std::uint32_t events) {
  epoll_event event{};
  event.events = events;
  event.data.fd = fd;  // handed back to us by epoll_wait
  if (::epoll_ctl(epoll, operation, fd, &event) == 0) return true;
  std::perror("epoll_ctl");
  return false;
}

}  // namespace

void run_event_loop(int listener) {
  const int flags = ::fcntl(listener, F_GETFL);
  if (flags < 0 || ::fcntl(listener, F_SETFL, flags | O_NONBLOCK) < 0) {
    std::perror("fcntl");
    return;
  }
  const UniqueFd epoll(::epoll_create1(0));
  if (!epoll.valid()) {
    std::perror("epoll_create1");
    return;
  }
  if (!watch(epoll.get(), EPOLL_CTL_ADD, listener, EPOLLIN)) return;

  std::unordered_map<int, Connection> connections;  // keyed by descriptor
  bool accept_paused = false;
  Clock::time_point resume_at;
  std::array<epoll_event, 64> events;

  while (true) {
    // Sleep until something is ready. The timeout matters only while paused.
    const int timeout = accept_paused ? kAcceptPause.count() : -1;
    const int count = ::epoll_wait(epoll.get(), events.data(),
                                   events.size(), timeout);
    if (count < 0) {
      if (errno == EINTR) continue;
      std::perror("epoll_wait");
      return;
    }

    if (accept_paused && Clock::now() >= resume_at) {
      if (!watch(epoll.get(), EPOLL_CTL_MOD, listener, EPOLLIN)) return;
      accept_paused = false;
    }

    for (int i = 0; i < count; ++i) {
      const int fd = events[i].data.fd;

      if (fd == listener) {
        // One per event; epoll reports the listener again if more are queued.
        UniqueFd client(::accept4(listener, nullptr, nullptr, SOCK_NONBLOCK));
        if (client.valid()) {
          set_nodelay(client.get());
          const int client_fd = client.get();
          if (watch(epoll.get(), EPOLL_CTL_ADD, client_fd, EPOLLIN)) {
            connections.emplace(client_fd, Connection(std::move(client)));
          }
        } else if (errno == EMFILE || errno == ENFILE || errno == ENOBUFS ||
                   errno == ENOMEM) {
          // Sleeping would freeze every client, so ignore the listener a while.
          std::perror("accept");
          if (!watch(epoll.get(), EPOLL_CTL_MOD, listener, 0)) return;
          accept_paused = true;
          resume_at = Clock::now() + kAcceptPause;
        } else if (errno != EAGAIN && errno != EINTR &&
                   errno != ECONNABORTED && errno != EPROTO) {
          std::perror("accept");
          return;
        }
        continue;
      }

      const auto found = connections.find(fd);
      if (found == connections.end()) continue;
      Connection& connection = found->second;

      const bool was_writing = connection.wants_write();
      bool keep = false;
      try {
        keep = connection.on_ready();
        if (!keep) {
          std::fprintf(stderr, "session ended: %s\n",
                       to_string(connection.end_reason()));
        }
      } catch (const std::exception& error) {  // e.g. out of memory
        std::fprintf(stderr, "session failed: %s\n", error.what());
      }

      if (keep && connection.wants_write() != was_writing) {
        keep = watch(epoll.get(), EPOLL_CTL_MOD, fd,
                     connection.wants_write() ? EPOLLOUT : EPOLLIN);
      }
      // Closing the descriptor also removes it from epoll.
      if (!keep) connections.erase(found);
    }
  }
}

}  // namespace tcpbench
