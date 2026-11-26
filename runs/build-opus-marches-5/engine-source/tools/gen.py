import subprocess, sys, random, concurrent.futures as cf
sys.path.insert(0, 'tools'); import fast
ENG, N, MS, OUT = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
START = "ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B"
def legal_marches(pos):
    out = subprocess.run(["./castle", "legal", pos], capture_output=True, text=True).stdout
    return [m for m in out.split(":", 1)[1].split() if '-' in m]
def game(seed):
    rnd = random.Random(seed)
    pos = START
    for _ in range(rnd.choice([2, 3, 4])):
        pos = fast.apply(pos, rnd.choice(legal_marches(pos)))
    hist = []
    while fast.status(pos)["over"] != "yes":
        hist.append(pos)
        out = subprocess.run([ENG, "analyze", pos, MS], capture_output=True, text=True, timeout=20).stdout.split()
        moves = out[0::2]; scores = list(map(int, out[1::2]))
        # mostly best, sometimes a near-best move for diversity
        cand = [m for m, s in zip(moves, scores) if s >= scores[0] - 2]
        m = rnd.choice(cand) if rnd.random() < 0.15 else moves[0]
        pos = fast.apply(pos, m)
    sc = fast.status(pos)["score"]
    b = int(sc.split(",")[0].split()[1]); r = int(sc.split(",")[1].split()[1])
    return [(p, b - r) for p in hist]
with cf.ThreadPoolExecutor(9) as ex, open(OUT, "a") as f:
    for res in ex.map(game, (lambda b: range(b, b + N))(random.randrange(10**6))):
        for p, d in res: f.write(f"{p}|{d}\n")
        f.flush()
