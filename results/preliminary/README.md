# PRELIMINARY: what limits throughput (64-byte messages)

**Do not quote these as benchmark results.** They were taken to check whether the
load generator or the server is the limit, before any optimization. Runs are
short and the causes suggested below are not yet confirmed with `perf`.

## Files

- `bottleneck_64b.csv`: raw data, one row per run
- `bottleneck_64b.py`: the script that produced it (takes the output CSV path)

## Setup

- Date: 2026-12-23
- Code: commit `4ea7767` plus the Stage 4 load generator, not yet committed
- i7-12700H laptop on AC power, Windows "Balanced" power plan
- WSL2, Ubuntu 26.04.1, kernel 6.18.58.1, loopback
- g++ 15.2.0, `-O2 -g -DNDEBUG`
- 1 s warm-up, 4 s measured, 3 trials, run order shuffled
- Server on virtual CPUs 0-9 and generator on 10-19, unless the CSV says otherwise
- The pool server had `--threads max(20, connections)`

## CSV columns

`gen` is generator threads; `rate` is messages/s; `p50` and `p99` are in
microseconds; `*_cpu`, `gen_total` and `gen_busiest` are percent of one core;
`unanswered` is connections with no reply; `*_sleeps` is voluntary context
switches per message.

## What limits each setup

| Server | Connections | Limit | Evidence (median messages/s) |
|---|---|---|---|
| All four | 1 | Neither | Both about 44% CPU, taking turns waiting |
| Blocking | 10, 100 | Neither | Same speed as 1 connection; 9 or 99 get no reply |
| Thread-per-client, pool | 10 | Generator with 1-2 threads, neither with 4-8 | Levels off at 111k-124k |
| Thread-per-client, pool | 100 | Generator with 1-4 threads, both close with 8 | 51k with 1 thread, 634k-657k with 8 (server 894% of 1000%) |
| Thread-per-client, pool | 100, server on 5 CPUs | Server | Server 498-499%, 409k-467k |
| epoll | 10, 100 | Unclear with 1 generator thread, server with 2 or more | Server 97-100% throughout; generator threads at most 39% busy with 2 or more |

epoll with 100 connections and 4 generator threads varied widely between trials
(53k, 118k, 138k).

## "Neither": thread wake-ups (likely, not confirmed)

With one connection, each side sleeps about once per message. Putting both
programs on one CPU raised throughput from about 17k to 93k-96k messages/s.

For epoll with 10 connections, server CPU per message rose as the generator
slept more often:

| Generator threads | Generator sleeps per message | Server CPU per message |
|---|---|---|
| 1 | 0.01 | 4.6 us |
| 2 | 0.38 | 10.2 us |
| 4 | 0.57 | 13.3 us |
| 8 | 0.87 | 17.9 us |

This suggests roughly 15 us of the sender's CPU per wake-up in this virtual
machine. The cost may be much lower outside WSL2.

## What this means for measuring optimizations

- Do not use one-connection throughput: wake-ups would hide most changes.
- Main measure: server CPU time per message.
- epoll: 100 connections, 1 generator thread.
- Thread-per-client and pool: 100 connections, 8 generator threads, 5 server CPUs.
- These verdicts cover 64 bytes only. Repeat the check for larger messages.
