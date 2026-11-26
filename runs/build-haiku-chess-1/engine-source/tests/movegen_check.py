# Compares ./engine legal with ./castle legal on random games played by the referee.
import random, subprocess, sys, os
W = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
def run(args):
    return subprocess.run(args, cwd=W, capture_output=True, text=True).stdout
def legal_ref(fen):
    out = run(['./castle', 'legal', fen]).strip()
    if ':' in out: out = out.split(':', 1)[1]
    return sorted(out.split())
def legal_eng(fen):
    return sorted(run(['./engine', 'legal', fen]).split())
def status(fen):
    return run(['./castle', 'status', fen])
def apply(fen, mv):
    out = run(['./castle', 'apply', fen, mv])
    for line in out.splitlines():
        if line.startswith('position:'):
            return line.split(':', 1)[1].strip()
    return None
games = int(sys.argv[1]) if len(sys.argv) > 1 else 10
seed = int(sys.argv[2]) if len(sys.argv) > 2 else 1
random.seed(seed)
start = 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1'
positions = 0; bad = 0
for g in range(games):
    fen = start
    for ply in range(200):
        ref = legal_ref(fen)
        eng = legal_eng(fen)
        positions += 1
        if ref != eng:
            bad += 1
            print('MISMATCH', fen, 'ref-only', sorted(set(ref)-set(eng)), 'eng-only', sorted(set(eng)-set(ref)))
            break
        if not ref or 'over: yes' in status(fen):
            break
        mv = random.choice(ref)
        nxt = apply(fen, mv)
        if nxt is None:
            print('APPLY FAILED', fen, mv); bad += 1; break
        fen = nxt
print('positions', positions, 'mismatches', bad)
