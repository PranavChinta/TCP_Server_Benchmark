# Stage 5, change 2: one `recv` per message

An 8 KiB read buffer per connection fetches the length and payload together.
Before: Stage 4 server code (`740d83b`). After: the change, not yet committed.
The same load generator drove both.

**Outcome: kept for `epoll`, undone for the threaded servers.**

## Setup

Same as `../stage5_buffer_reuse/`: i7-12700H laptop, WSL2 Ubuntu 26.04.1,
loopback, `-O2 -g`, 2 s warm-up, 10 s measured, 5 trials, shuffled order,
before/after alternated. blocking: 1 connection. epoll: 100 connections, 1
generator thread (2 at 64 KiB). Threaded: 100 connections, 8 generator threads,
5 server CPUs.

## Pass rule, set before measuring

Threaded and `epoll` judged separately; all must hold: about 1 `recv` per
message at 64 B and 4 KiB; at 64 B, CPU per message better in all 5 trials and
by at least 5% in the median; at 4 KiB and 64 KiB, median CPU no more than 5%
worse; median p99 no more than 10% worse; at most 1 MiB extra with 100 idle
connections.

## Results

`recv` calls per message: 1.0 at 64 B and 4 KiB (was 2), 2.0 at 64 KiB.

Change in server CPU per message (negative is better):

| Server | Size | Median of paired changes | Each trial |
|---|---|---|---|
| epoll | 64 B | -5.1% | -5.2, -4.5, -5.1, -3.4, -5.2 |
| epoll | 4 KiB | -1.2% | -1.2, -0.4, -0.5, -3.3, -1.6 |
| epoll | 64 KiB | -2.1% | -2.1, +4.2, -7.5, +2.3, -6.4 |
| thread-per-client | 64 B | -2.6% | -12.3, +5.8, -2.6, +1.8, -10.6 |
| thread-per-client | 4 KiB | -2.6% | +0.3, -3.4, -2.6, +0.3, -8.3 |
| thread-per-client | 64 KiB | -3.4% | -3.4, +10.2, -8.4, -6.8, +12.7 |
| pool | 64 B | -3.6% | -7.2, +1.6, +6.3, -3.6, -4.2 |
| pool | 4 KiB | -5.1% | +1.2, -5.1, -17.0, -4.4, -5.9 |
| pool | 64 KiB | +4.3% | +1.8, +5.1, +9.2, -6.2, +4.3 |
| blocking | 64 B | -1.3% | -2.9, -0.9, -4.3, +0.3, -1.3 |
| blocking | 4 KiB | +0.7% | -1.6, -1.4, +1.2, +1.4, +0.7 |
| blocking | 64 KiB | +0.6% | +0.6, -0.6, -1.0, +5.6, +7.2 |

- `epoll` passed, narrowly. CPU is reported to the nearest 1% of a core, so
  -5.1% is not distinguishable from the 5% limit; throughput rose 4.5%
  (240.4k to 251.4k messages/s). The gain was in the same direction in all 5
  trials. No gain is claimed at 64 KiB.
- The threaded servers failed: at 64 B, two of five trials were worse for both.
- Median p99 was within the limit everywhere. No connection failed.

Extra memory with 100 idle connections: 0.4 to 0.8 MiB, the same after each
had received a 1 MiB message.

Files: `compare.csv`, `compare_idle.csv`, `compare.py`,
`threaded_single_recv.patch` (the part that was undone).
