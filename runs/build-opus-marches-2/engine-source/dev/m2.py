import sys, match
from multiprocessing import Pool
# A at msA, B at msB
if __name__ == '__main__': cmdA, msA, cmdB, msB, pairs = sys.argv[1], int(sys.argv[2]), sys.argv[3], int(sys.argv[4]), int(sys.argv[5])
import subprocess, random
def play(args):
    seed, aBlue, cmdA, msA, cmdB, msB = args
    rnd = random.Random(seed); p = match.START
    for _ in range(2): p = match.apply(p, rnd.choice([m for m in match.legal(p) if '-' in m]))
    while not match.over(p):
        blue = p.endswith('B'); a = blue == aBlue
        lm = match.legal(p)
        if lm == ['pass']: p = match.apply(p, 'pass'); continue
        cmd, ms = (cmdA, msA) if a else (cmdB, msB)
        out = subprocess.run(cmd.split()[:1] + ['move', p, str(ms)] + cmd.split()[1:], capture_output=True, text=True).stdout.strip()
        if out not in lm: print("ILLEGAL", cmd, p, out); return 0 if a else 1
        p = match.apply(p, out)
    return 1 if (match.score(p) > 0) == aBlue else 0
if __name__ == '__main__':
  with Pool(9) as pool: res = pool.map(play, [(1000 + i, b, cmdA, msA, cmdB, msB) for i in range(pairs) for b in (True, False)])
  print(f"A wins {sum(res)}/{len(res)}")
