import subprocess, sys, random
from concurrent.futures import ThreadPoolExecutor
A, B, N, MS = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
START = "bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"
def run(*a): return subprocess.run(a, capture_output=True, text=True).stdout
def legal(p): return run("./castle", "legal", p).split(":",1)[1].split()
def apply(p, m):
    for line in run("./castle", "apply", p, m).splitlines():
        if line.startswith("position:"): return line.split(":",1)[1].strip()
def game(i):
    rnd = random.Random(i // 2)
    p = START
    for _ in range(4): p = apply(p, rnd.choice(legal(p)))
    eng = [A, B] if i % 2 == 0 else [B, A]   # eng[0] plays Pearl
    seen = {}
    for ply in range(400):
        st = run("./castle", "status", p)
        if "over: yes" in st:
            if "winner: Pearl" in st: w = 0
            elif "winner: Ink" in st: w = 1
            else: print("draw-status", ply, p, flush=True); return 0.5
            return 1.0 if eng[w] == A else 0.0
        k = " ".join(p.split()[:4]); seen[k] = seen.get(k, 0) + 1
        if seen[k] >= 3: print("draw-rep", ply, p, flush=True); return 0.5
        side = 0 if p.split()[1] == "P" else 1
        mv = run(eng[side], "move", p, MS).strip()
        if mv not in legal(p): print("ILLEGAL", eng[side], p, mv, flush=True); return 0.0 if eng[side] == A else 1.0
        p = apply(p, mv)
    return 0.5
with ThreadPoolExecutor(int(sys.argv[5]) if len(sys.argv) > 5 else 6) as ex:
    res = list(ex.map(game, range(N)))
print(A, "score", sum(res), "/", N, res)
