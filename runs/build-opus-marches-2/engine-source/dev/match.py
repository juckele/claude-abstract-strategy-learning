#!/usr/bin/env python3
# Self-play: python3 match.py "<cmdA>" "<cmdB>" pairs ms
import sys, subprocess, random, os
SEED = int(os.environ.get("SEED", "1000"))
from multiprocessing import Pool

START = "ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B"
DR = [1,1,0,-1,-1,-1,0,1]; DC = [0,1,1,1,0,-1,-1,-1]

def parse(p):
    rows, s = p.split()
    rows = rows.split('/')
    b = [[None]*9 for _ in range(9)]
    for i, r in enumerate(rows):
        for c, ch in enumerate(r):
            b[8-i][c] = ch
    return b, s

def fmt(b, s):
    return '/'.join(''.join(b[r]) for r in range(8, -1, -1)) + ' ' + s

def troop(ch, s):
    return (ch in 'ABCD') if s == 'B' else (ch in 'abcd')

def legal(p):
    b, s = parse(p)
    mv = []
    for r in range(9):
        for c in range(9):
            ch = b[r][c]
            if not troop(ch, s): continue
            n = 'abcd'.index(ch.lower()) + 1
            for d in range(8):
                rr, cc = r + DR[d]*n, c + DC[d]*n
                if not (0 <= rr < 9 and 0 <= cc < 9): continue
                if any(b[r+DR[d]*k][c+DC[d]*k] != '.' for k in range(1, n)): continue
                t = b[rr][cc]
                if t == '.' or troop(t, 'R' if s == 'B' else 'B'):
                    mv.append(f"{'abcdefghi'[c]}{r+1}-{'abcdefghi'[cc]}{rr+1}")
            mv.append(f"{'abcdefghi'[c]}{r+1}#")
    return mv or ['pass']

def apply(p, m):
    b, s = parse(p)
    ns = 'R' if s == 'B' else 'B'
    if m == 'pass': return fmt(b, ns)
    wall = 'W' if s == 'B' else 'w'
    if m.endswith('#'):
        c, r = 'abcdefghi'.index(m[0]), int(m[1]) - 1
        b[r][c] = wall
    else:
        a, t = m.split('-')
        c, r = 'abcdefghi'.index(a[0]), int(a[1]) - 1
        cc, rr = 'abcdefghi'.index(t[0]), int(t[1]) - 1
        ch = b[r][c]
        n = 'abcd'.index(ch.lower())
        b[r][c] = '.'
        b[rr][cc] = wall if n == 0 else ('ABCD'[n-1] if s == 'B' else 'abcd'[n-1])
    return fmt(b, ns)

def over(p):
    return not any(ch in 'ABCDabcd' for ch in p.split()[0])

def score(p):
    b, _ = parse(p)
    d = 0
    for r in range(9):
        for c in range(9):
            if b[r][c] == 'W': d += r + 1
            elif b[r][c] == 'w': d -= 9 - r
    return d

def play(args):
    cmdA, cmdB, ms, seed, aBlue = args
    rnd = random.Random(seed)
    p = START
    for _ in range(2):
        p = apply(p, rnd.choice([m for m in legal(p) if '-' in m]))
    while not over(p):
        blue = p.endswith('B')
        cmd = cmdA if blue == aBlue else cmdB
        lm = legal(p)
        if lm == ['pass']:
            p = apply(p, 'pass'); continue
        out = subprocess.run(cmd.split() [:1] + ['move', p, str(ms)] + cmd.split()[1:], capture_output=True, text=True).stdout.strip()
        if out not in lm:
            print("ILLEGAL", cmd, p, out, flush=True)
            return -1 if blue == aBlue else 1
        p = apply(p, out)
    d = score(p)
    bluewin = d > 0
    return (1 if bluewin == aBlue else 0), d

if __name__ == '__main__':
    cmdA, cmdB, pairs, ms = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
    jobs = []
    for i in range(pairs):
        jobs.append((cmdA, cmdB, ms, SEED + i, True))
        jobs.append((cmdA, cmdB, ms, SEED + i, False))
    with Pool(int(sys.argv[5]) if len(sys.argv) > 5 else 4) as pool:
        res = pool.map(play, jobs)
    w = sum(r[0] for r in res if isinstance(r, tuple))
    print(f"A wins {w}/{len(res)}  diffs(blue-red) {[r[1] for r in res]}")
