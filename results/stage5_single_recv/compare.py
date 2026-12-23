"""Stage 5: one recv per message, before vs after. Usage: compare.py OUTPUT.csv"""
import csv, os, random, re, socket, struct, subprocess, sys, time

# Build the old commit (740d83b) into before-bin and the new code into after-bin.
DIRS = {"before": os.path.expanduser("~/build/before-bin/"),
        "after": os.path.expanduser("~/build/single-bin/")}
LOADGEN = DIRS["before"] + "load_generator"  # the same generator for both
PORT = 9170
WARMUP, DURATION, TRIALS = 2, 10, 5
SERVERS = {"blocking": "blocking_server", "per-client": "thread_per_client_server",
           "pool": "thread_pool_server", "epoll": "epoll_server"}
SIZES = (64, 4096, 65536)


def setup(name, size):  # connections, generator threads, server CPUs
    if name == "blocking":
        return 1, 1, "0-9"
    if name == "epoll":
        return 100, 2 if size == 65536 else 1, "0-9"
    return 100, 8, "0-4"


def start(build, name, cpus):
    args = ["--threads", "100"] if name == "pool" else []
    server = subprocess.Popen(["taskset", "-c", cpus, DIRS[build] + SERVERS[name], "--port", str(PORT), *args],
                              stderr=subprocess.DEVNULL)
    time.sleep(0.4)
    return server


def memory(pid):  # (current, peak) resident memory in MiB
    text = open(f"/proc/{pid}/status").read()
    return tuple(int(re.search(rf"^{k}:\s+(\d+)", text, re.M)[1]) / 1024 for k in ("VmRSS", "VmHWM"))


def stop(server):
    server.terminate()
    server.wait()


def run(build, name, size):
    conns, gen, cpus = setup(name, size)
    server = start(build, name, cpus)
    load = subprocess.Popen(["taskset", "-c", "10-19", LOADGEN, "--port", str(PORT), "--connections", str(conns),
                             "--threads", str(gen), "--size", str(size), "--warmup", str(WARMUP),
                             "--duration", str(DURATION), "--server-pid", str(server.pid)],
                            stdout=subprocess.PIPE, text=True)
    time.sleep(WARMUP + DURATION / 2)
    rss = memory(server.pid)[0]
    out = load.communicate(timeout=60)[0]
    peak = memory(server.pid)[1]
    stop(server)
    num = lambda p: float(re.search(p, out)[1])
    rate, cpu = num(r"throughput: (\d+)"), num(r"server CPU: (\d+)")
    return dict(build=build, server=name, size=size, conns=conns, gen=gen, server_cpus=cpus, rate=rate,
                p50=num(r"p50=([\d.]+)"), p99=num(r"p99=([\d.]+)"), gen_busiest=num(r"busiest thread (\d+)"),
                server_cpu=cpu, us_per_msg=round(cpu / 100 / rate * 1e6, 3), rss_mib=round(rss, 2),
                peak_mib=round(peak, 2), failed=num(r"failed connections: (\d+)"), unanswered=num(r"no reply: (\d+)"))


def idle(build, name, conns=100, size=1 << 20):
    """Worst case: every connection sends one large message, then stays open and quiet."""
    server = start(build, name, "0-9")
    before = memory(server.pid)[0]
    socks = [socket.create_connection(("127.0.0.1", PORT), timeout=20) for _ in range(conns)]
    frame = struct.pack(">I", size) + bytes(size)
    for s in socks:
        s.sendall(frame)
        reply = bytearray()
        while len(reply) < len(frame):
            chunk = s.recv(len(frame) - len(reply))
            assert chunk, "server closed early"
            reply += chunk
        assert reply == frame
    time.sleep(1)
    held = memory(server.pid)[0]
    for s in socks:
        s.close()
    time.sleep(1)
    closed = memory(server.pid)[0]
    stop(server)
    return dict(build=build, server=name, conns=conns, start_mib=round(before, 2), idle_mib=round(held, 2),
                after_close_mib=round(closed, 2))


def write(path, rows):
    with open(path, "w", newline="") as f:
        w = csv.DictWriter(f, rows[0].keys(), lineterminator="\n")
        w.writeheader()
        w.writerows(rows)


def recv_calls(name, size):
    """System calls per message in the new build, from a separate short run."""
    conns, gen, cpus = setup(name, size)
    server = start("after", name, cpus)
    load = subprocess.Popen(["taskset", "-c", "10-19", LOADGEN, "--port", str(PORT), "--connections", str(conns),
                             "--threads", str(gen), "--size", str(size), "--warmup", "0", "--duration", "3"],
                            stdout=subprocess.DEVNULL)
    time.sleep(1)
    err = subprocess.run(["perf", "stat", "-x", ",", "-p", str(server.pid), "-e",
                          "syscalls:sys_enter_recvfrom,syscalls:sys_enter_sendto", "--", "sleep", "1"],
                         stderr=subprocess.PIPE, text=True).stderr
    load.wait()
    stop(server)
    recv, send = [int(l.split(",")[0]) for l in err.splitlines() if "sys_enter" in l]
    return recv / send


for size in SIZES:
    print(f"recv calls per send, {size} B:", {n: round(recv_calls(n, size), 2) for n in SERVERS}, flush=True)
idle_rows = [idle(b, n, 1 if n == "blocking" else 100, size) | {"size": size}
             for size in (64, 1 << 20) for n in SERVERS for b in DIRS]
write(sys.argv[1].replace(".csv", "_idle.csv"), idle_rows)
rows = []
configs = [(n, s) for s in SIZES for n in SERVERS]
for trial in range(TRIALS):
    order = configs[:]
    random.Random(trial).shuffle(order)
    for i, (name, size) in enumerate(order):
        pair = ["before", "after"] if (trial + i) % 2 == 0 else ["after", "before"]
        for build in pair:
            rows.append(run(build, name, size) | {"trial": trial})
        write(sys.argv[1], rows)
    print(f"trial {trial} done", flush=True)

print("\nidle after one message per connection (MiB)")
for r in idle_rows:
    print("  {size:>7} B {build:<6} {server:<10} conns={conns:<3} start={start_mib:.1f} idle={idle_mib:.1f} closed={after_close_mib:.1f}".format(**r))
print("\nmedians before -> after [min-max]; change = median of the per-trial paired changes")
for name, size in configs:
    g = {b: [r for r in rows if (r["build"], r["server"], r["size"]) == (b, name, size)] for b in DIRS}
    med = lambda b, k: sorted(r[k] for r in g[b])[TRIALS // 2]
    span = lambda b, k: f"{min(r[k] for r in g[b]):g}-{max(r[k] for r in g[b]):g}"
    print(f"### {name} {size}B")
    for k in ("us_per_msg", "rate", "p99", "peak_mib", "rss_mib", "server_cpu", "gen_busiest"):
        changes = sorted(100 * (a[k] / b[k] - 1) for a, b in zip(g["after"], g["before"]))
        print(f"  {k:<11} {med('before', k):>10g} -> {med('after', k):<10g} [{span('before', k)}] [{span('after', k)}]"
              f"  change {changes[TRIALS // 2]:+.1f}% ({changes[0]:+.1f}..{changes[-1]:+.1f})")
    print("  failed/unanswered:", sum(r["failed"] + r["unanswered"] for b in DIRS for r in g[b]))
