import subprocess, sys, random
from concurrent.futures import ThreadPoolExecutor
CASTLE = sys.argv[1]; A = sys.argv[2]; B = sys.argv[3]; NG = int(sys.argv[4]); MS = sys.argv[5]
OPEN = ["rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"]
def castle(*a):
    return subprocess.run([CASTLE]+list(a), capture_output=True, text=True).stdout
def apply(fen, m):
    for l in castle("apply", fen, m).splitlines():
        if l.startswith("position:"): return l.split(":",1)[1].strip()
    return None
def legal(fen):
    o = castle("legal", fen)
    return o.split(":",1)[1].split() if ":" in o else []
def play(g):
    rnd = random.Random(g // 2)
    fen = OPEN[0]
    for _ in range(4):  # random 4-ply opening, same for pair
        fen = apply(fen, rnd.choice(sorted(legal(fen))))
    white = A if g % 2 == 0 else B
    seen = {}
    for ply in range(400):
        lm = legal(fen)
        key = " ".join(fen.split()[:4])
        seen[key] = seen.get(key, 0) + 1
        parts = fen.split()
        st = castle("status", fen)
        if "over: yes" in st:
            if "winner: White" in st: res = 1.0
            elif "winner: Black" in st: res = 0.0
            else: return 0.5
            return res if white == A else 1 - res
        if seen[key] >= 3 or int(parts[4]) >= 100: return 0.5
        eng = white if parts[1] == 'w' else (B if white == A else A)
        mv = subprocess.run([eng, "move", fen, MS], capture_output=True, text=True).stdout.strip()
        if mv not in lm:
            print("ILLEGAL", eng, fen, mv, flush=True)
            loser_white = parts[1] == 'w'
            res = 0.0 if loser_white else 1.0
            return res if white == A else 1 - res
        fen = apply(fen, mv)
    return 0.5
with ThreadPoolExecutor(int(sys.argv[6]) if len(sys.argv) > 6 else 2) as ex:
    res = list(ex.map(play, range(NG)))
s = sum(res)
print(f"A score {s}/{NG}  results {res}")
