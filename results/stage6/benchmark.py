#!/usr/bin/env python3
"""Stage 6: compare the server designs. Takes a little over 4 minutes.

Usage (Linux, at least 20 CPUs): python3 benchmark.py [BUILD_DIR]
BUILD_DIR defaults to ~/build/tcpbench. Writes results.csv next to this file.
"""
import csv, os, random, re, subprocess, sys, time

BUILD = os.path.expanduser(sys.argv[1] if len(sys.argv) > 1 else "~/build/tcpbench")
OUTPUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "results.csv")
PORT = 9180
WARMUP, DURATION, TRIALS = 1, 3, 3
SERVER_CPUS, GENERATOR_CPUS = "0-4", "10-19"  # the same limit for every server
SERVERS = {"blocking": "blocking_server", "per-client": "thread_per_client_server",
           "pool": "thread_pool_server", "epoll": "epoll_server"}


def setups():  # (group, server, clients, message bytes, generator threads, pool workers)
    out = [("A", s, 1, 64, 1, 1) for s in SERVERS]
    for gen in (1, 8):
        out += [("B", s, 100, 64, gen, 100) for s in ("per-client", "pool", "epoll")]
        out += [("C", s, 100, 65536, gen, 0) for s in ("per-client", "epoll")]
        out += [("D", s, 1000, 64, gen, 0) for s in ("per-client", "epoll")]
    return out


def run(group, name, clients, size, gen, workers):
    args = ["--threads", str(workers)] if name == "pool" else []
    server = subprocess.Popen(["taskset", "-c", SERVER_CPUS, f"{BUILD}/{SERVERS[name]}", "--port", str(PORT), *args],
                              stderr=subprocess.DEVNULL)
    try:
        time.sleep(0.4)
        if server.poll() is not None:
            sys.exit(f"{name} did not start; is port {PORT} free?")
        out = subprocess.run(["taskset", "-c", GENERATOR_CPUS, f"{BUILD}/load_generator", "--port", str(PORT),
                              "--connections", str(clients), "--threads", str(gen), "--size", str(size),
                              "--warmup", str(WARMUP), "--duration", str(DURATION), "--server-pid", str(server.pid)],
                             stdout=subprocess.PIPE, text=True, timeout=60).stdout
        status = open(f"/proc/{server.pid}/status").read()
    finally:
        server.terminate()
        server.wait()

    def number(pattern):
        return float(re.search(pattern, out)[1])

    rate, cpu = number(r"throughput: (\d+)"), number(r"server CPU: (\d+)")
    return dict(group=group, server=name, clients=clients, size=size, gen_threads=gen, rate=rate,
                p50_us=number(r"p50=([\d.]+)"), p95_us=number(r"p95=([\d.]+)"), p99_us=number(r"p99=([\d.]+)"),
                server_cpu_percent=cpu, cpu_us_per_msg=round(cpu / 100 / rate * 1e6, 2),
                peak_mib=round(int(re.search(r"VmHWM:\s+(\d+)", status)[1]) / 1024, 1),
                gen_busiest_percent=number(r"busiest thread (\d+)"),
                failed=int(number(r"failed connections: (\d+)")), no_reply=int(number(r"no reply: (\d+)")))


def main():
    if os.cpu_count() < 20:
        sys.exit("This script pins programs to CPUs 0-19; edit SERVER_CPUS and GENERATOR_CPUS.")
    started = time.time()
    rows = []
    for trial in range(TRIALS):
        order = setups()
        random.Random(trial).shuffle(order)
        for setup in order:
            rows.append(run(*setup) | {"trial": trial})
    rows.append(run("E", "pool", 100, 64, 8, 20) | {"trial": 0})

    with open(OUTPUT, "w", newline="") as f:
        writer = csv.DictWriter(f, rows[0].keys(), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)

    print("group server      clients   size gen  msg/s median (min-max)      p50us   p95us   p99us  us/msg peakMiB genBusy noReply failed")
    for key in setups() + [("E", "pool", 100, 64, 8, 20)]:
        group, name, clients, size, gen, _ = key
        g = [r for r in rows if (r["group"], r["server"], r["gen_threads"]) == (group, name, gen)]
        med = lambda k: sorted(r[k] for r in g)[len(g) // 2]
        rates = [r["rate"] for r in g]
        mark = "*" if med("gen_busiest_percent") >= 95 else " "
        print(f"{group:<5} {name:<11} {clients:>7} {size:>6} {gen:>3}  {med('rate'):>8.0f} ({min(rates):.0f}-{max(rates):.0f}){'':<3}"
              f" {med('p50_us'):>7.0f} {med('p95_us'):>7.0f} {med('p99_us'):>7.0f} {med('cpu_us_per_msg'):>7.2f}"
              f" {med('peak_mib'):>7.1f} {med('gen_busiest_percent'):>6.0f}{mark} {med('no_reply'):>7} {med('failed'):>6}")
    print("* generator thread at least 95% busy: do not use this throughput to pick a winner")
    print(f"{len(rows)} runs in {time.time() - started:.0f} s")


if __name__ == "__main__":
    main()
