# Plays engine A against engine B through the referee. Usage: match.py A B games ms seed
import random, subprocess, sys, os
W = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
def ref(args):
    return subprocess.run(['./castle'] + args, cwd=W, capture_output=True, text=True).stdout
def legal_ref(fen):
    out = ref(['legal', fen]).strip()
    return out.split(':', 1)[1].split() if ':' in out else []
def apply(fen, mv):
    for line in ref(['apply', fen, mv]).splitlines():
        if line.startswith('position:'): return line.split(':', 1)[1].strip()
def status(fen):
    out = ref(['status', fen])
    over = 'over: yes' in out
    winner = None
    for line in out.splitlines():
        if line.startswith('winner:'): winner = line.split(':', 1)[1].strip()
    return over, winner
def engine_move(path, fen, ms):
    out = subprocess.run([path, 'move', fen, str(ms)], capture_output=True, text=True).stdout.split()
    return out[0] if out else None
A, B, games, ms, seed = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4], int(sys.argv[5])
random.seed(seed)
start = 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1'
score = {'A': 0.0, 'B': 0.0}
for g in range(games):
    a_white = (g % 2 == 0)
    fen = start
    for _ in range(4):  # random opening for variety
        r = legal_ref(fen)
        if not r: break
        fen = apply(fen, random.choice(r))
    for ply in range(300):
        over, winner = status(fen)
        if over:
            if winner == 'White': score['A' if a_white else 'B'] += 1
            elif winner == 'Black': score['B' if a_white else 'A'] += 1
            else: score['A'] += 0.5; score['B'] += 0.5
            break
        to_move_white = fen.split()[1] == 'w'
        eng = A if (to_move_white == a_white) else B
        mv = engine_move(eng, fen, ms)
        if mv is None or mv not in legal_ref(fen):
            print('ILLEGAL/NONE from', eng, 'in', fen, mv, flush=True)
            score['B' if eng == A else 'A'] += 1
            break
        fen = apply(fen, mv)
    else:
        score['A'] += 0.5; score['B'] += 0.5
    print(f"game {g+1}: A={score['A']} B={score['B']}", flush=True)
print('FINAL A', score['A'], 'B', score['B'])
