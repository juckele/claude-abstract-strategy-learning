# Plays random games through the referee and times ./engine analyze on each position.
import random, subprocess, sys, time, os
W = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
def run(args):
    return subprocess.run(args, cwd=W, capture_output=True, text=True).stdout
def legal_ref(fen):
    out = run(['./castle', 'legal', fen]).strip()
    if ':' in out: out = out.split(':', 1)[1]
    return out.split()
def apply(fen, mv):
    for line in run(['./castle', 'apply', fen, mv]).splitlines():
        if line.startswith('position:'): return line.split(':', 1)[1].strip()
games, seed, ms = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
random.seed(seed)
start = 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1'
worst = []
for g in range(games):
    fen = start
    for ply in range(120):
        ref = legal_ref(fen)
        if not ref: break
        if ply >= 10 and ply % 3 == 0:
            t = time.time()
            subprocess.run([os.path.join(W, 'engine'), 'analyze', fen, ms], capture_output=True)
            dt = 1000 * (time.time() - t)
            worst.append((dt, fen))
        fen2 = apply(fen, random.choice(ref))
        if fen2 is None: break
        fen = fen2
worst.sort(reverse=True)
for dt, f in worst[:5]: print(f"{dt:7.1f} ms  {f}")
print('positions timed', len(worst))
