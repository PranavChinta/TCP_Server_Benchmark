# Stage 5, change 1: reuse receive buffers

Before: commit `740d83b` (a new, zero-filled buffer for every message).
After: each thread or connection keeps one buffer that only grows. The change
was not yet committed when measured. The same load generator drove both.

## Setup

- i7-12700H laptop, WSL2 Ubuntu 26.04.1, loopback, g++ 15.2.0, `-O2 -g`
- 2 s warm-up, 10 s measured, 5 trials, run order shuffled, before/after alternated
- blocking: 1 connection. epoll: 100 connections, 1 generator thread (2 at 64 KiB),
  server CPUs 0-9. Thread-per-client and pool: 100 connections, 8 generator
  threads, server CPUs 0-4. Generator on CPUs 10-19.
- The pool had 100 workers

## Server CPU time per message (microseconds, median of 5)

"Change" is the median of the per-trial paired changes, with its range. A range
that crosses zero means no clear difference. Negative is better.

| Server | Size | Before | After | Change (range) |
|---|---|---|---|---|
| blocking | 64 B | 25.35 | 24.69 | -3.2% (-5.0..+3.1) |
| thread-per-client | 64 B | 10.62 | 10.53 | -0.6% (-3.6..+6.9) |
| pool | 64 B | 10.39 | 10.48 | +0.4% (-5.3..+3.1) |
| epoll | 64 B | 4.17 | 4.15 | -0.7% (-15.4..+4.5) |
| blocking | 4 KiB | 26.59 | 25.65 | -3.5% (-15.3..+3.2) |
| thread-per-client | 4 KiB | 11.69 | 11.25 | -4.5% (-6.3..+2.0) |
| pool | 4 KiB | 11.47 | 11.17 | -3.5% (-8.8..+2.6) |
| epoll | 4 KiB | 4.81 | 4.79 | -0.5% (-1.7..+0.4) |
| blocking | 64 KiB | 43.71 | 42.71 | -1.4% (-4.5..+10.5) |
| thread-per-client | 64 KiB | 48.44 | 44.50 | -3.6% (-9.4..-2.7) |
| pool | 64 KiB | 51.21 | 45.59 | -7.0% (-21.9..+2.2) |
| epoll | 64 KiB | 25.60 | 28.88 | **+17.6%** (-5.3..+33.8) |

At 64 KiB, throughput went 102.8k to 111.7k messages/s (thread-per-client),
97.3k to 109.0k (pool) and 39.1k to 34.6k (epoll). No connection failed or went
unanswered. Every column is in `compare.csv`.

## Memory (resident, MiB)

After each connection sent one 1 MiB message and stayed open (`compare_idle.csv`):

| Server | Connections | Before | After | After closing them |
|---|---|---|---|---|
| blocking | 1 | 4.0 | 4.9 | 3.9 |
| thread-per-client | 100 | 17.7 | 105.2 | 17.1 |
| pool | 100 | 17.7 | 105.2 | 17.8 |
| epoll | 100 | 5.0 | 104.4 | 4.0 |

Peak memory under load was unchanged except for epoll: 3.98 to 4.22 MiB at
4 KiB and 4.04 to 10.12 MiB at 64 KiB.

## Follow-up at 64 KiB (`why.py`)

Microseconds of server CPU per message. The split comes from one profiled run
each, so treat it as indicative.

| Server, connections | Before / after, median of 3 | Copying | User-space memset |
|---|---|---|---|
| epoll, 10 | 24.6 / 25.6 | 5.7 / 6.4 | 1.3 / 0.1 |
| epoll, 100 | 28.8 / 31.0 | 6.4 / 9.0 | 1.1 / 0.0 |
| thread-per-client, 10 | 58.4 / 57.5 | 10.0 / 10.9 | 3.3 / 0.1 |
| thread-per-client, 100 | 46.8 / 47.2 | 10.5 / 15.7 | 6.3 / 0.0 |

The zero-filling is gone, but with 100 connections copying got slower. A likely
cause, not confirmed (WSL2 exposes no cache counters): before, a freed buffer
was handed straight to the next message and stayed in the CPU cache; now 100
separate buffers do not fit. Note that thread-per-client at 100 connections
showed no gain in this shorter follow-up.

## Second try for epoll: shared spare buffers (undone)

A connection returned its buffer after each reply, and the next message took the
most recently returned one. At most 8 buffers of up to 128 KiB were held.
Compared with the Stage 4 build at 64 KiB, 2 generator threads, 2 s warm-up,
10 s measured, 3 trials. Rule set before measuring: keep it only if CPU per
message improved in all 3 trials at 100 connections and was no worse at 10.

| Connections | CPU per message, change in each trial | Peak memory |
|---|---|---|
| 10 | -1.8%, -6.5%, -9.7% | unchanged, about 4 MiB |
| 100 | -7.4%, -12.4%, **+5.5%** | unchanged, about 4 MiB |

Five of six trials improved, but the rule was not met, so epoll is back to the
Stage 4 code. This is inconclusive rather than proof that it does not help.
Files: `spares.csv`, `spares_compare.py`, `epoll_spare_buffers.patch`.

## Outcome: buffer reuse was not adopted

The threaded change was undone too: the gain appeared only at 64 KiB (and was
not repeated for thread-per-client in the follow-up), while idle connections
held much more memory. All servers are back to the Stage 4 receive code.
`threaded_buffer_reuse.patch` holds the change that was measured.
