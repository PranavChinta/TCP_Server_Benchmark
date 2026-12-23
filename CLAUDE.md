# C++ TCP Server Benchmark

A new-grad resume project to learn networking, concurrency and performance, and
to explain every design choice in interviews. All servers are echo servers using
one protocol: 4-byte unsigned big-endian length, then payload (max 1 MiB).

## Stages

| # | Stage | Status |
|---|---|---|
| 1 | Blocking echo server, one client at a time | Done |
| 2 | Thread-per-client and thread pool servers | Done |
| 3 | Nonblocking `epoll` server | Done |
| 4 | Load generator: throughput, p50/p95/p99, CPU use | Done |
| 5 | Profile with `perf`, optimize, re-measure | In progress |
| 6 | Compare architectures across client counts and message sizes | Not started |

Stage 5 so far: profiled (most server CPU time is in the kernel). Results and
pass rules are in `results/stage5_*/`:

- Buffer reuse: not adopted (little or no gain, more idle memory).
- One `recv` per message (8 KiB read buffer): kept for `epoll` only, about 5%
  less CPU per message at 64 B. The threaded servers showed no clear gain and
  still use two `recv` calls. Say so when comparing them in Stage 6.

Next proposed change: batched replies (needs several messages in flight in the
load generator). Not started. The blocking server can be left out of full
before/after runs.

## Build and test

C++17, CMake, Linux. The repo is on Windows; build in WSL2 (distro `Ubuntu`),
with build output outside the repo:

```sh
cmake -S . -B ~/build/tcpbench
cmake --build ~/build/tcpbench
ctest --test-dir ~/build/tcpbench --output-on-failure
```

ThreadSanitizer, in a separate build directory:

```sh
cmake -S . -B ~/build/tcpbench-tsan -DTCPBENCH_TSAN=ON
cmake --build ~/build/tcpbench-tsan
ctest --test-dir ~/build/tcpbench-tsan --output-on-failure
```

See `README.md` for how to run the servers and the load generator.

## Benchmark rules

- Never invent numbers or assume `epoll` will win.
- Use a warm-up and repeated trials, and report the spread.
- Keep settings consistent, and alternate before/after builds.
- Check whether the load generator or the server is the limit, for each server,
  connection count and message size. See `results/preliminary/README.md`.
- State the setup: WSL2, loopback, one machine. Mark early results preliminary.

## How I work

- Short, plain-English explanations focused on new-grad interview fundamentals.
  Mark what is only an implementation detail.
- No quizzes.
- One stage or change at a time. Don't implement later work early.
- Wait for my OK before changing code or moving to the next step.
- Never commit or push; I do that myself.
- Ask before installing anything.
- Favor correctness and clarity; no unnecessary libraries or abstractions.
