"""Why did 64 KiB change the way it did? Vary connections, then profile."""
import collections, re, subprocess, sys, time
exec(open("compare.py").read().split("idle_rows =")[0])
WARMUP, DURATION = 1, 5


def quick(build, name, conns, record=False):
    gen, cpus = (2 if name == "epoll" else 8), ("0-9" if name == "epoll" else "0-4")
    server = start(build, name, cpus)
    load = subprocess.Popen(["taskset", "-c", "10-19", LOADGEN, "--port", str(PORT), "--connections", str(conns),
                             "--threads", str(gen), "--size", "65536", "--warmup", str(WARMUP), "--duration",
                             str(DURATION), "--server-pid", str(server.pid)], stdout=subprocess.PIPE, text=True)
    share = None
    if record:
        time.sleep(2)
        data = f"/tmp/why-{build}-{name}-{conns}.data"
        subprocess.run(["perf", "record", "-e", "cpu-clock", "-F", "1999", "-p", str(server.pid), "-o", data,
                        "--", "sleep", "3"], stderr=subprocess.DEVNULL)
    out = load.communicate(timeout=60)[0]
    stop(server)
    num = lambda p: float(re.search(p, out)[1])
    rate, cpu = num(r"throughput: (\d+)"), num(r"server CPU: (\d+)")
    if record:
        text = subprocess.run(["perf", "report", "-i", data, "--no-children", "--sort", "symbol", "--stdio"],
                              stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True).stdout
        share = collections.Counter()
        for pct, sym in re.findall(r"^\s+([\d.]+)%\s+\[.\] (\S+)", text, re.M):
            key = ("copy" if re.search("copy_to_iter|copy_from_iter|rep_movs", sym) else
                   "user memset" if "memset" in sym else "page clearing" if "clear_page" in sym else
                   "lock/wake" if "spin_unlock_irqrestore" in sym else "other")
            share[key] += float(pct)
    return rate, cpu / 100 / rate * 1e6, share


for name in ("epoll", "per-client"):
    for conns in (10, 100):
        res = {b: [] for b in DIRS}
        for trial in range(3):
            for b in (["before", "after"] if trial % 2 == 0 else ["after", "before"]):
                res[b].append(quick(b, name, conns))
        for b in DIRS:
            us = sorted(r[1] for r in res[b])
            rate, cost, share = quick(b, name, conns, record=True)
            parts = "  ".join(f"{k}={v / 100 * cost:.1f}" for k, v in share.most_common())
            print(f"{name} conns={conns} {b:<6} us/msg {us[0]:.1f}/{us[1]:.1f}/{us[2]:.1f}"
                  f" | profiled run {cost:.1f} us: {parts}", flush=True)
