#!/usr/bin/env python3
"""Self-play match: match.py engA engB games ms [threads]. Uses the referee for rules."""
import subprocess, sys, random, threading, urllib.request, urllib.parse

URL = "http://127.0.0.1:31588"

def ref(cmd, **kw):
    data = urllib.parse.urlencode(kw).encode()
    return urllib.request.urlopen(URL + "/" + cmd, data).read().decode()

def parse(txt):
    d = {}
    for line in txt.splitlines():
        if ":" in line:
            k, v = line.split(":", 1); d[k.strip()] = v.strip()
    return d

START = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"

def opening(seed):
    rnd = random.Random(seed)
    fen = START
    for _ in range(4):
        moves = ref("legal", position=fen).split(":", 1)[1].split()
        fen = parse(ref("apply", position=fen, move=rnd.choice(moves)))["position"]
    return fen

def play(white, black, fen, ms):
    seen = {}
    for ply in range(400):
        key = " ".join(fen.split()[:4])
        seen[key] = seen.get(key, 0) + 1
        if seen[key] >= 3: return 0.5
        st = parse(ref("status", position=fen))
        if st.get("over") == "yes":
            w = st.get("winner", "")
            return 1.0 if w == "White" else 0.0 if w == "Black" else 0.5
        eng = white if fen.split()[1] == "w" else black
        try:
            mv = subprocess.run([eng, "move", fen, str(ms)], capture_output=True, text=True, timeout=60).stdout.strip()
        except subprocess.TimeoutExpired:
            print("TIMEOUT", eng, fen, flush=True); return 0.0 if eng == white else 1.0
        r = parse(ref("apply", position=fen, move=mv))
        if "position" not in r:
            print("ILLEGAL", eng, fen, mv, flush=True); return 0.0 if eng == white else 1.0
        fen = r["position"]
    return 0.5

def main():
    a, b, games, ms = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
    th = int(sys.argv[5]) if len(sys.argv) > 5 else 6
    res = {"a": 0.0, "n": 0}
    lock = threading.Lock()
    jobs = list(range(games // 2))
    def worker():
        while True:
            with lock:
                if not jobs: return
                j = jobs.pop()
            fen = opening(1000 + j)
            s1 = play(a, b, fen, ms)
            s2 = 1 - play(b, a, fen, ms)
            with lock:
                res["a"] += s1 + s2; res["n"] += 2
                print(f"{res['n']}: A {res['a']}/{res['n']}", flush=True)
    ts = [threading.Thread(target=worker) for _ in range(th)]
    for t in ts: t.start()
    for t in ts: t.join()
    n = res["n"]; s = res["a"] / n
    import math
    elo = -400 * math.log10(1 / s - 1) if 0 < s < 1 else float("inf") * (1 if s else -1)
    print(f"FINAL A score {res['a']}/{n} = {s:.3f}  elo {elo:+.0f}")

main()
