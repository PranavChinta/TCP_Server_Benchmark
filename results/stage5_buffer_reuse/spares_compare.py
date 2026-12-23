"""epoll at 64 KiB: Stage 4 build vs shared spare buffers. Usage: spares_compare.py OUTPUT.csv"""
import os, sys
exec(open("compare.py").read().split("idle_rows =")[0])
DIRS = {"stage4": os.path.expanduser("~/build/before-bin/"), "spares": os.path.expanduser("~/build/spares-bin/")}
CONNS = 100


def setup(name, size):
    return CONNS, 2, "0-9"


for b in DIRS:
    print("idle, 100 connections after one 1 MiB message each:", idle(b, "epoll"), flush=True)
rows = []
for trial in range(3):
    for i, CONNS in enumerate((10, 100)):
        for b in (["stage4", "spares"] if (trial + i) % 2 == 0 else ["spares", "stage4"]):
            rows.append(run(b, "epoll", 65536) | {"trial": trial})
write(sys.argv[1], rows)
for conns in (10, 100):
    for k in ("us_per_msg", "rate", "p99", "peak_mib", "gen_busiest", "server_cpu", "failed", "unanswered"):
        g = {b: [r[k] for r in rows if r["build"] == b and r["conns"] == conns] for b in DIRS}
        change = [f"{100 * (a / b - 1):+.1f}%" for a, b in zip(g["spares"], g["stage4"]) if b]
        print(f"conns={conns:<4}{k:<12} stage4={g['stage4']} spares={g['spares']} change={change}")
