import subprocess, sys, random, concurrent.futures as cf
A, B, N, MS = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
START = "ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B"
def castle(*a):
    return subprocess.run(["./castle", *a], capture_output=True, text=True).stdout
def apply(pos, m):
    out = castle("apply", pos, m)
    for l in out.splitlines():
        if l.startswith("position:"): return l.split(":",1)[1].strip()
    raise Exception("bad apply "+m+" "+out)
def status(pos):
    out = castle("status", pos)
    d = {}
    for l in out.splitlines():
        k, _, v = l.partition(":"); d[k.strip()] = v.strip()
    return d
def game(seed, ablue):
    rnd = random.Random(seed)
    pos = START
    for _ in range(2):
        ms = castle("legal", pos).split(":",1)[1].split()
        ms = [m for m in ms if '-' in m]
        pos = apply(pos, rnd.choice(ms))
    while True:
        st = status(pos)
        if st["over"] == "yes" if "over" in st else False: break
        side = pos.split()[1]
        eng = A if (side == 'B') == ablue else B
        m = subprocess.run([eng, "move", pos, MS], capture_output=True, text=True, timeout=10).stdout.strip()
        pos = apply(pos, m)
    sc = st["score"]  # "Blue x, Red y"
    b = int(sc.split(",")[0].split()[1]); r = int(sc.split(",")[1].split()[1])
    bluewin = b > r
    awin = bluewin == ablue
    return awin, (b - r) * (1 if ablue else -1)
import importlib.util,sys as _s
_s.path.insert(0,'tools')
import fast
apply=fast.apply; status=fast.status
res = []
with cf.ThreadPoolExecutor(8) as ex:
    futs = [ex.submit(game, i // 2, i % 2 == 0) for i in range(N)]
    for f in futs:
        res.append(f.result()); print(len(res), res[-1], flush=True)
w = sum(1 for a, d in res if a)
print(f"A wins {w}/{len(res)}  avg diff {sum(d for a,d in res)/len(res):.2f}")
