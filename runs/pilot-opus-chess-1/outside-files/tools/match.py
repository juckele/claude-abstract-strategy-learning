import subprocess, sys, random, concurrent.futures as cf
CASTLE = '/private/tmp/castle-runs/pilot-opus-chess-1/work/castle'
START = 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1'
OPEN = ['e2e4 e7e5','e2e4 c7c5','d2d4 d7d5','d2d4 g8f6','c2c4 e7e5','g1f3 d7d5','e2e4 e7e6','e2e4 c7c6',
        'd2d4 f7f5','e2e4 d7d6','c2c4 c7c5','b1c3 d7d5','e2e4 g8f6','d2d4 e7e6','g2g3 e7e5','f2f4 d7d5']
def apply(fen, mv):
    out = subprocess.run([CASTLE,'apply',fen,mv],capture_output=True,text=True).stdout
    for l in out.splitlines():
        if l.startswith('position:'): return l.split(':',1)[1].strip()
    return None
def status(fen):
    out = subprocess.run([CASTLE,'status',fen],capture_output=True,text=True).stdout
    if 'over: yes' in out:
        for l in out.splitlines():
            if l.startswith('result:') or l.startswith('winner:'): return l
    return None
def game(a, b, opening, ms):
    fen = START
    for mv in opening.split(): fen = apply(fen, mv)
    engines = {'w': a, 'b': b}
    seen = {}
    for ply in range(400):
        key = ' '.join(fen.split()[:4]); seen[key] = seen.get(key,0)+1
        if seen[key] >= 3: return 0.5
        st = status(fen)
        if st:
            if 'draw' in st: return 0.5
            return 1.0 if 'White' in st or 'white' in st else 0.0
        side = fen.split()[1]
        try:
            mv = subprocess.run([engines[side],'move',fen,str(ms)],capture_output=True,text=True,timeout=ms*2/1000+0.5).stdout.strip()
        except subprocess.TimeoutExpired:
            return 0.0 if side=='w' else 1.0
        nf = apply(fen, mv)
        if nf is None:
            print('ILLEGAL', engines[side], fen, mv, file=sys.stderr); return 0.0 if side=='w' else 1.0
        fen = nf
    return 0.5
def main():
    a, b, n, ms = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
    jobs = []
    with cf.ThreadPoolExecutor(int(sys.argv[5]) if len(sys.argv)>5 else 4) as ex:
        for i in range(n):
            op = OPEN[(i//2) % len(OPEN)]
            if i % 2 == 0: jobs.append((ex.submit(game, a, b, op, ms), 0))
            else: jobs.append((ex.submit(game, b, a, op, ms), 1))
        score = 0
        for f, flip in jobs:
            r = f.result(); s = r if flip == 0 else 1 - r; score += s
        print(f'{a} vs {b}: {score}/{n}')
main()
