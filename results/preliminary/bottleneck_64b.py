"""Find what limits throughput: vary generator threads, then server CPUs."""
import csv, glob, os, random, re, subprocess, sys, time

BIN = os.path.expanduser("~/build/tcpbench/")
PORT = 9150
WARMUP, DURATION, TRIALS = 1, 4, 3
SERVERS = {"blocking": "blocking_server", "per-client": "thread_per_client_server",
           "pool": "thread_pool_server", "epoll": "epoll_server"}


def sleeps(pid):
    """Voluntary context switches (a thread going to sleep), all threads."""
    total = 0
    for path in glob.glob(f"/proc/{pid}/task/*/status"):
        try:
            total += int(re.search(r"^voluntary_ctxt_switches:\s+(\d+)", open(path).read(), re.M)[1])
        except OSError:
            pass
    return total


def run(name, conns, gen, server_cpus="0-9", gen_cpus="10-19"):
    args = ["--threads", str(max(20, conns))] if name == "pool" else []
    server = subprocess.Popen(["taskset", "-c", server_cpus, BIN + SERVERS[name], "--port", str(PORT), *args],
                              stderr=subprocess.DEVNULL)
    time.sleep(0.4)
    load = subprocess.Popen(["taskset", "-c", gen_cpus, BIN + "load_generator", "--port", str(PORT),
                             "--connections", str(conns), "--threads", str(gen), "--size", "64",
                             "--warmup", str(WARMUP), "--duration", str(DURATION),
                             "--server-pid", str(server.pid)], stdout=subprocess.PIPE, text=True)
    time.sleep(WARMUP + 0.5)
    t0, s0, g0 = time.monotonic(), sleeps(server.pid), sleeps(load.pid)
    time.sleep(DURATION - 1)
    t1, s1, g1 = time.monotonic(), sleeps(server.pid), sleeps(load.pid)
    out = load.communicate(timeout=30)[0]
    server.terminate()
    server.wait()

    def num(pattern):
        return float(re.search(pattern, out)[1])
    rate = num(r"throughput: (\d+)")
    return dict(server=name, conns=conns, gen=gen, server_cpus=server_cpus, gen_cpus=gen_cpus,
                rate=rate, p50=num(r"p50=([\d.]+)"), p99=num(r"p99=([\d.]+)"),
                gen_total=num(r"generator CPU: (\d+)"), gen_busiest=num(r"busiest thread (\d+)"),
                server_cpu=num(r"server CPU: (\d+)"), unanswered=num(r"no reply: (\d+)"),
                failed=num(r"failed connections: (\d+)"),
                server_sleeps=(s1 - s0) / (t1 - t0) / rate, gen_sleeps=(g1 - g0) / (t1 - t0) / rate)


configs = [("blocking", 1, 1), ("blocking", 10, 1), ("blocking", 10, 4), ("blocking", 100, 1), ("blocking", 100, 4)]
for name in ("per-client", "pool", "epoll"):
    configs.append((name, 1, 1))
    for conns in (10, 100):
        for gen in (1, 2, 4, 8):
            configs.append((name, conns, gen))
# Half the server CPUs: matters only if the server is short of CPU.
for name in ("per-client", "pool"):
    for conns in (10, 100):
        configs.append((name, conns, 8, "0-4"))
# One connection: both programs on one CPU, or on two threads of one core.
for name in ("blocking", "epoll"):
    configs.append((name, 1, 1, "0", "0"))
    configs.append((name, 1, 1, "0", "1"))

rows = []
for trial in range(TRIALS):
    random.seed(trial)
    order = configs[:]
    random.shuffle(order)
    for config in order:
        rows.append(run(*config) | {"trial": trial})

with open(sys.argv[1], "w", newline="") as f:
    writer = csv.DictWriter(f, rows[0].keys())
    writer.writeheader()
    writer.writerows(rows)

print("msg/s is min-median-max of 3; the other columns are medians; CPU 100 = one core")
print(f"{'server':<11}{'conns':>5}{'gen':>4} {'srvCPUs':>7} {'genCPUs':>7} {'msg/s (k)':>19} {'p50us':>7} {'genBusy':>7} {'genTot':>6} "
      f"{'srvCPU':>6} {'srvSleep/msg':>12} {'genSleep/msg':>12} {'noReply':>7} {'failed':>6}")
for c in configs:
    c = c + ("0-9", "10-19")[len(c) - 3:]
    g = [r for r in rows if (r["server"], r["conns"], r["gen"], r["server_cpus"], r["gen_cpus"]) == c]
    med = lambda k: sorted(r[k] for r in g)[len(g) // 2]
    rates = sorted(r["rate"] / 1000 for r in g)
    print(f"{c[0]:<11}{c[1]:>5}{c[2]:>4} {c[3]:>7} {c[4]:>7} {rates[0]:>6.1f}-{rates[1]:.1f}-{rates[2]:<6.1f} {med('p50'):>7.0f} "
          f"{med('gen_busiest'):>7.0f} {med('gen_total'):>6.0f} {med('server_cpu'):>6.0f} "
          f"{med('server_sleeps'):>12.2f} {med('gen_sleeps'):>12.2f} {med('unanswered'):>7.0f} {med('failed'):>6.0f}")
