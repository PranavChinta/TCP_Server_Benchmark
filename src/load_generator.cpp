// Stage 4: load generator. Every connection sends a message, waits for the
// echo, then sends the next one (a "closed loop").

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "tcpbench/protocol.hpp"
#include "tcpbench/server_common.hpp"
#include "tcpbench/stats.hpp"
#include "tcpbench/unique_fd.hpp"

namespace {

using namespace tcpbench;
using Clock = std::chrono::steady_clock;  // never jumps, unlike wall time

struct Options {
  ServerOptions server;
  unsigned connections = 1;
  unsigned size = 64;  // payload bytes
  unsigned threads = 1;
  unsigned warmup = 2;     // seconds, not recorded
  unsigned duration = 10;  // seconds, recorded
  unsigned server_pid = 0;  // 0: do not report server CPU
};

struct Window {
  Clock::time_point begin, end;  // the measured period
};

struct Client {
  UniqueFd fd;
  std::vector<unsigned char> request, reply;  // whole frames
  std::size_t done = 0;                       // bytes sent or received
  bool sending = true;
  bool failed = false;
  std::uint64_t replies = 0;  // during the measured period
  Clock::time_point started;
};

struct Result {
  std::vector<std::uint64_t> latencies_ns;
  double cpu_seconds = 0;
};

bool send_some(Client& client) {
  while (client.done < client.request.size()) {
    const ssize_t n =
        ::send(client.fd.get(), client.request.data() + client.done,
               client.request.size() - client.done, MSG_NOSIGNAL);
    if (n >= 0) {
      client.done += static_cast<std::size_t>(n);
    } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
      return true;
    } else if (errno != EINTR) {
      return false;
    }
  }
  client.sending = false;
  client.done = 0;
  return true;
}

bool start_request(Client& client) {
  client.started = Clock::now();
  client.sending = true;
  client.done = 0;
  return send_some(client);
}

bool receive_some(Client& client, const Window& window, Result& result) {
  while (client.done < client.reply.size()) {
    const ssize_t n =
        ::recv(client.fd.get(), client.reply.data() + client.done,
               client.reply.size() - client.done, 0);
    if (n > 0) {
      client.done += static_cast<std::size_t>(n);
    } else if (n == 0) {
      return false;  // the server closed the connection
    } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
      return true;
    } else if (errno != EINTR) {
      return false;
    }
  }

  const Clock::time_point now = Clock::now();
  if (client.reply != client.request) return false;  // corrupted echo
  if (now >= window.begin && now < window.end) {
    const auto latency = std::chrono::duration_cast<std::chrono::nanoseconds>(
        now - client.started);
    result.latencies_ns.push_back(latency.count());
    ++client.replies;
  }
  return start_request(client);
}

double thread_cpu_seconds() {
  timespec time{};
  ::clock_gettime(CLOCK_THREAD_CPUTIME_ID, &time);
  return time.tv_sec + time.tv_nsec / 1e9;
}

bool watch(int epoll, int operation, Client& client) {
  epoll_event event{};
  event.events = client.sending ? EPOLLOUT : EPOLLIN;
  event.data.ptr = &client;
  return ::epoll_ctl(epoll, operation, client.fd.get(), &event) == 0;
}

void fail(Client& client) {
  client.failed = true;
  client.fd.reset();  // closing also removes it from epoll
}

// One thread drives its share of the connections.
void drive(std::vector<Client*> clients, Window window, Result& result) {
  result.latencies_ns.reserve(1u << 21);  // avoid growing while measuring
  const UniqueFd epoll(::epoll_create1(0));
  for (Client* client : clients) {
    if (!start_request(*client) ||
        !watch(epoll.get(), EPOLL_CTL_ADD, *client)) {
      fail(*client);
    }
  }

  std::array<epoll_event, 64> events;
  double cpu_at_begin = -1;
  while (true) {
    const Clock::time_point now = Clock::now();
    if (cpu_at_begin < 0 && now >= window.begin) {
      cpu_at_begin = thread_cpu_seconds();
    }
    if (now >= window.end) break;

    // Short timeout so the thread notices the start and end of the window.
    const int count =
        ::epoll_wait(epoll.get(), events.data(), events.size(), 10);
    if (count < 0 && errno != EINTR) {
      std::perror("epoll_wait");
      for (Client* client : clients) fail(*client);
      break;
    }
    for (int i = 0; i < count; ++i) {
      Client& client = *static_cast<Client*>(events[i].data.ptr);
      const bool was_sending = client.sending;
      bool ok = client.sending ? send_some(client)
                               : receive_some(client, window, result);
      if (ok && client.sending != was_sending) {
        ok = watch(epoll.get(), EPOLL_CTL_MOD, client);
      }
      if (!ok) fail(client);
    }
  }
  if (cpu_at_begin >= 0) {
    result.cpu_seconds = thread_cpu_seconds() - cpu_at_begin;
  }
}

bool connect_client(const Options& options, unsigned id, Client& client) {
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(options.server.port);
  if (::inet_pton(AF_INET, options.server.host, &address.sin_addr) != 1) {
    std::fprintf(stderr, "invalid IPv4 address: %s\n", options.server.host);
    return false;
  }
  client.fd.reset(::socket(AF_INET, SOCK_STREAM, 0));
  if (!client.fd.valid() ||
      ::connect(client.fd.get(), reinterpret_cast<const sockaddr*>(&address),
                sizeof address) < 0 ||
      ::fcntl(client.fd.get(), F_SETFL, O_NONBLOCK) < 0) {
    std::perror("connect");
    return false;
  }
  set_nodelay(client.fd.get());

  const Header header = encode_length(options.size);
  client.request.assign(header.begin(), header.end());
  for (unsigned i = 0; i < options.size; ++i) {
    client.request.push_back(static_cast<unsigned char>(id + i));
  }
  client.reply.resize(client.request.size());
  return true;
}

// CPU seconds used so far by all threads of a process, or -1.
double process_cpu_seconds(unsigned pid) {
  std::ifstream file("/proc/" + std::to_string(pid) + "/stat");
  std::string line;
  std::uint64_t ticks = 0;
  if (!std::getline(file, line) || !parse_cpu_ticks(line, ticks)) return -1;
  return static_cast<double>(ticks) / ::sysconf(_SC_CLK_TCK);
}

bool parse_number(const char* text, unsigned min, unsigned max,
                  unsigned& number) {
  const char* end = text + std::strlen(text);
  const auto result = std::from_chars(text, end, number);
  return result.ec == std::errc() && result.ptr == end && number >= min &&
         number <= max;
}

bool parse_options(int argc, char** argv, Options& o) {
  if (argc % 2 != 1) return false;  // every flag needs a value
  for (int i = 1; i < argc; i += 2) {
    const std::string_view flag = argv[i];
    const char* value = argv[i + 1];
    bool ok;
    if (flag == "--connections") {
      ok = parse_number(value, 1, 10000, o.connections);
    } else if (flag == "--size") {
      ok = parse_number(value, 0, kMaxPayload, o.size);
    } else if (flag == "--threads") {
      ok = parse_number(value, 1, 256, o.threads);
    } else if (flag == "--warmup") {
      ok = parse_number(value, 0, 3600, o.warmup);
    } else if (flag == "--duration") {
      ok = parse_number(value, 1, 3600, o.duration);
    } else if (flag == "--server-pid") {
      ok = parse_number(value, 1, 1u << 30, o.server_pid);
    } else {
      ok = parse_common_flag(flag, value, o.server);
    }
    if (!ok) return false;
  }
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  Options options;
  if (!parse_options(argc, argv, options)) {
    std::fprintf(stderr,
                 "usage: %s [--host IPv4] [--port N] [--connections N] "
                 "[--size BYTES] [--threads N] [--warmup SEC] "
                 "[--duration SEC] [--server-pid PID]\n",
                 argv[0]);
    return 2;
  }
  const unsigned threads = std::min(options.threads, options.connections);

  std::vector<Client> clients(options.connections);
  for (unsigned i = 0; i < options.connections; ++i) {
    if (!connect_client(options, i, clients[i])) return 1;
  }

  Window window;
  window.begin = Clock::now() + std::chrono::seconds(options.warmup);
  window.end = window.begin + std::chrono::seconds(options.duration);

  std::vector<Result> results(threads);
  std::vector<std::thread> workers;
  for (unsigned t = 0; t < threads; ++t) {
    std::vector<Client*> share;
    for (unsigned i = t; i < options.connections; i += threads) {
      share.push_back(&clients[i]);
    }
    workers.emplace_back(drive, std::move(share), window, std::ref(results[t]));
  }

  double server_before = -1, server_after = -1;
  if (options.server_pid != 0) {
    std::this_thread::sleep_until(window.begin);
    server_before = process_cpu_seconds(options.server_pid);
    std::this_thread::sleep_until(window.end);
    server_after = process_cpu_seconds(options.server_pid);
  }
  for (std::thread& worker : workers) worker.join();

  std::vector<std::uint64_t> latencies;
  double total_cpu = 0, busiest_cpu = 0;
  for (const Result& result : results) {
    latencies.insert(latencies.end(), result.latencies_ns.begin(),
                     result.latencies_ns.end());
    total_cpu += result.cpu_seconds;
    busiest_cpu = std::max(busiest_cpu, result.cpu_seconds);
  }
  std::sort(latencies.begin(), latencies.end());

  unsigned failed = 0, unanswered = 0;
  for (const Client& client : clients) {
    failed += client.failed;
    unanswered += client.replies == 0;
  }

  const double seconds = options.duration;
  const double rate = latencies.size() / seconds;
  std::printf("connections=%u size=%u threads=%u warmup=%us measured=%us\n",
              options.connections, options.size, threads, options.warmup,
              options.duration);
  std::printf("replies: %zu\n", latencies.size());
  std::printf("throughput: %.0f messages/s, %.2f MiB/s each way\n", rate,
              rate * options.size / (1u << 20));
  std::printf("latency us: p50=%.1f p95=%.1f p99=%.1f max=%.1f\n",
              percentile(latencies, 50) / 1e3, percentile(latencies, 95) / 1e3,
              percentile(latencies, 99) / 1e3,
              percentile(latencies, 100) / 1e3);
  std::printf("failed connections: %u, connections with no reply: %u\n", failed,
              unanswered);
  std::printf("generator CPU: %.0f%% of one core (busiest thread %.0f%%)\n",
              100 * total_cpu / seconds, 100 * busiest_cpu / seconds);
  if (server_before >= 0 && server_after >= 0) {
    std::printf("server CPU: %.0f%% of one core\n",
                100 * (server_after - server_before) / seconds);
  } else if (options.server_pid != 0) {
    std::printf("server CPU: unavailable\n");
  }
  if (busiest_cpu / seconds > 0.8) {
    std::printf("WARNING: the load generator may be the bottleneck\n");
  }
  return failed == 0 && !latencies.empty() ? 0 : 1;
}
