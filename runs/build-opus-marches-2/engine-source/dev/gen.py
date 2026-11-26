import sys, random, subprocess, match
from multiprocessing import Pool
def game(args):
    seed, cmd, ms = args
    rnd = random.Random(seed); p = match.START; pos = []
    for _ in range(rnd.randint(2, 6)): p = match.apply(p, rnd.choice(match.legal(p)))
    while not match.over(p):
        pos.append(p)
        lm = match.legal(p)
        if lm == ['pass']: m = 'pass'
        elif rnd.random() < 0.05: m = rnd.choice(lm)
        else: m = subprocess.run(cmd.split()[:1] + ['move', p, str(ms)] + cmd.split()[1:], capture_output=True, text=True).stdout.strip()
        p = match.apply(p, m)
    d = match.score(p)
    return [(q, d) for q in pos]
if __name__ == '__main__':
    n, cmd, ms, out, s0 = int(sys.argv[1]), sys.argv[2], int(sys.argv[3]), sys.argv[4], int(sys.argv[5])
    with Pool(9) as pool:
        res = pool.map(game, [(s0 + i, cmd, ms) for i in range(n)])
    with open(out, 'w') as f:
        for g in res:
            for q, d in g: f.write(f"{q}\t{d}\n")
