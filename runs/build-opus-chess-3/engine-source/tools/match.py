#!/usr/bin/env python3
"""Self-play match: match.py engA engB games ms [parallel]"""
import subprocess, sys, threading, urllib.request, urllib.parse

URL = "http://127.0.0.1:26243"
START = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"
OPENINGS = [
    "e2e4 e7e5 g1f3 b8c6 f1b5", "e2e4 c7c5 g1f3 d7d6", "d2d4 d7d5 c2c4 e7e6", "d2d4 g8f6 c2c4 g7g6",
    "e2e4 e7e6 d2d4 d7d5", "e2e4 c7c6 d2d4 d7d5", "c2c4 e7e5 b1c3", "g1f3 d7d5 g2g3",
    "e2e4 e7e5 g1f3 g8f6", "d2d4 d7d5 g1f3 g8f6 c1f4", "e2e4 d7d5 e4d5 d8d5", "d2d4 f7f5",
    "e2e4 g7g6 d2d4 f8g7", "c2c4 c7c5 g1f3 g8f6", "e2e4 c7c5 b1c3 b8c6 g2g3", "d2d4 g8f6 c2c4 e7e6 b1c3 f8b4",
]

def post(path, **kw):
    data = urllib.parse.urlencode(kw).encode()
    return urllib.request.urlopen(URL + "/" + path, data).read().decode()

def apply(fen, mv):
    out = post("apply", position=fen, move=mv)
    for line in out.splitlines():
        if line.startswith("position:"):
            return line.split(":", 1)[1].strip()
    raise RuntimeError("apply failed: %s %s %s" % (fen, mv, out))

def status(fen):
    return post("status", position=fen)

def play(white, black, opening, ms):
    fen = START
    seen = {}
    for mv in opening.split():
        fen = apply(fen, mv)
    for ply in range(400):
        key = " ".join(fen.split()[:4])
        seen[key] = seen.get(key, 0) + 1
        if seen[key] >= 3:
            return 0.5, "rep " + fen
        st = status(fen)
        if "over: yes" in st:
            if "White" in st.split("over: yes", 1)[1].split("\n")[1] if False else False:
                pass
            low = st.lower()
            if "winner: white" in low or "white wins" in low: return 1.0, "mate"
            if "winner: black" in low or "black wins" in low: return 0.0, "mate"
            return 0.5, st.replace("\n", " | ")
        eng = white if fen.split()[1] == "w" else black
        try:
            mv = subprocess.run([eng, "move", fen, str(ms)], capture_output=True, text=True, timeout=ms / 1000 * 2 + 0.5).stdout.strip()
        except subprocess.TimeoutExpired:
            return (0.0 if eng == white else 1.0), "timeout " + eng
        try:
            fen = apply(fen, mv)
        except Exception:
            return (0.0 if eng == white else 1.0), "illegal %s by %s at %s" % (mv, eng, fen)
    return 0.5, "maxlen"

def main():
    a, b, games, ms = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
    par = int(sys.argv[5]) if len(sys.argv) > 5 else 4
    results = [None] * games
    def worker(i):
        op = OPENINGS[(i // 2) % len(OPENINGS)]
        if i % 2 == 0:
            r, why = play(a, b, op, ms); sa = r
        else:
            r, why = play(b, a, op, ms); sa = 1 - r
        results[i] = sa
        print("game %d: A scores %.1f (%s)" % (i, sa, why), flush=True)
    sem = threading.Semaphore(par)
    def run(i):
        with sem: worker(i)
    ts = [threading.Thread(target=run, args=(i,)) for i in range(games)]
    for t in ts: t.start()
    for t in ts: t.join()
    s = sum(results)
    print("A %s: %.1f / %d" % (a, s, games))

main()
