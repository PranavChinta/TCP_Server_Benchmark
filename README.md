# C++ TCP Server Benchmark

Four TCP echo servers in C++17 on Linux, and a load generator to compare them.

| Server | How it handles clients |
|---|---|
| `blocking_server` | One client at a time |
| `thread_per_client_server` | A new thread for each client |
| `thread_pool_server` | Fixed worker threads; each stays with one client until it disconnects |
| `epoll_server` | One thread, nonblocking sockets, `epoll` |

Protocol: a 4-byte big-endian length, then the payload (at most 1 MiB).

## Results

**No design won everywhere.** The ranking flipped with the way the load arrived.

Setup: i7-12700H laptop, WSL2 (Ubuntu 26.04), loopback, `-O2`. Every server was
limited to the same 5 logical CPUs. 1 s warm-up, 3 s measured, median of 3 runs.

> **Not quite like for like:** only `epoll` reads a message with one `recv`; the
> other servers use two. This saved `epoll` about 5% of CPU per message at 64 B.

Each setup was run with 1 and with 8 load generator threads. `*` means the
generator was at least 95% busy, so that throughput may be its limit rather than
the server's.

| Clients, size | Server | 1 thread: msg/s | p99 ms | CPU µs/msg | 8 threads: msg/s | p99 ms | CPU µs/msg |
|---|---|---|---|---|---|---|---|
| 100, 64 B | thread-per-client | 62k* | 2.1 | 10.3 | 460k | 0.74 | 10.9 |
| 100, 64 B | thread pool | 52k* | 2.2 | 11.8 | 479k | 0.72 | 10.4 |
| 100, 64 B | `epoll` | 250k* | 0.73 | 4.0 | 76k | 1.6 | 13.1 |
| 100, 64 KiB | thread-per-client | 22k* | 5.2 | 37 | 105k | 2.5 | 48 |
| 100, 64 KiB | `epoll` | 37k* | 3.9 | 23 | 26k | 5.0 | 38 |
| 1000, 64 B | thread-per-client | 49k* | 21 | 12.4 | 429k † | 8.1 | 11.7 |
| 1000, 64 B | `epoll` | 243k* | 6.5 | 4.1 | 51k | 21 | 19.5 |

† In 2 of 3 runs, 40 and 65 of the 1000 clients got no reply, so p99 leaves them
out. Four later reruns served everyone. The cause is unknown.

**What it shows**

- **One client:** no clear difference. All four did 17k-21k messages/s, and
  their ranges overlapped.
- **Thread-per-client and pool** (100 clients, 64 B): no clear difference.
- **Threads can use several cores.** With 8 generator threads they did far more
  than the single `epoll` thread.
- **`epoll` was cheapest per message when work piled up** (about 4 µs at 64 B).
  When replies went to mostly sleeping clients, that rose to 13-20 µs.
  Waking a sleeping thread is the likely reason, but this is not confirmed.
- **A pool that is too small looks fast but isn't serving people.** With 20
  workers and 100 clients, it reported 192k messages/s and a p99 of 0.35 ms,
  while 80 clients got nothing (one run).
- **Memory:** at 1000 clients, peak resident memory was 13 MiB for
  thread-per-client and 8 MiB for `epoll`. Kernel memory is not included.

Raw data: [results/stage6/results.csv](results/stage6/results.csv).

## Optimizations tried

Profiling with `perf` showed most server CPU time is in the Linux kernel.

| Change | Result |
|---|---|
| One `recv` per message | Kept for `epoll`; no clear gain for the threaded servers |
| Reusing buffers | Dropped: little or no gain, and more memory |

Details are in `results/stage5_*/`.

## Limitations

- One laptop, inside a virtual machine, over loopback. No real network.
- Short runs and only 3 trials, so trust large differences only.
- Each client waits for its reply before sending again. A slow server therefore
  gets fewer requests, and p99 can look better than it would with real users.
- The load generator limits some setups.
- No batched replies, timeouts, graceful shutdown or TLS.

## Build and test

```sh
cmake -S . -B ~/build/tcpbench
cmake --build ~/build/tcpbench
ctest --test-dir ~/build/tcpbench --output-on-failure
```

To check for data races, build in another directory with `-DTCPBENCH_TSAN=ON`.

## Run

```sh
~/build/tcpbench/epoll_server --port 9000        # or any other server
~/build/tcpbench/load_generator --port 9000 --connections 100 --size 64 \
  --threads 8 --warmup 2 --duration 10
```

All servers take `--host` and `--port`. The pool also takes `--threads` and
`--queue`.

To repeat the comparison (under 5 minutes, needs 20 CPUs):

```sh
python3 results/stage6/benchmark.py
```
