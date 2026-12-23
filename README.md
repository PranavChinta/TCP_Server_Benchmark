# C++ TCP Server Benchmark

C++17 echo servers on Linux, built in stages. Current: **Stage 4**.

## Load generator

```sh
~/build/tcpbench/load_generator --connections 10 --size 64 --threads 1 \
  --warmup 2 --duration 10 --server-pid "$(pgrep -n epoll_server)"
```

Each connection waits for its echo before sending again, so a stalled server
also receives fewer requests and tail latency can look better than it would
for independent users (coordinated omission). Run it on an otherwise idle
machine, and give it more `--threads` to check it is not the limit.

| Server | Model |
|---|---|
| `blocking_server` | one client at a time |
| `thread_per_client_server` | a new thread for each connection |
| `thread_pool_server` | fixed workers and a bounded queue; a worker stays with its client until disconnect |
| `epoll_server` | one thread, nonblocking sockets, level-triggered `epoll` |

## Protocol

4-byte unsigned big-endian payload length, then the payload. Maximum payload is
1 MiB; empty payloads are allowed. A longer announced length closes the
connection.

## Build and test (Linux)

```sh
cmake -S . -B ~/build/tcpbench
cmake --build ~/build/tcpbench
ctest --test-dir ~/build/tcpbench --output-on-failure
```

## Race detection

```sh
cmake -S . -B ~/build/tcpbench-tsan -DTCPBENCH_TSAN=ON
cmake --build ~/build/tcpbench-tsan
ctest --test-dir ~/build/tcpbench-tsan --output-on-failure
```

## Run

```sh
~/build/tcpbench/blocking_server [--host 127.0.0.1] [--port 9000]
~/build/tcpbench/thread_per_client_server [--host 127.0.0.1] [--port 9000]
~/build/tcpbench/thread_pool_server [--host 127.0.0.1] [--port 9000] [--threads N] [--queue 64]
~/build/tcpbench/epoll_server [--host 127.0.0.1] [--port 9000]
```

`--threads` defaults to the CPU count.

In a second terminal:

```sh
printf '\0\0\0\5hello' | nc -N 127.0.0.1 9000 | od -c
```
