#!/usr/bin/env python3
# Plays engine A against engine B through the local referee. Usage:
#   match.py CASTLE ENGINE_A ENGINE_B GAMES MS [SEED]
import random
import subprocess
import sys

castle, eng_a, eng_b = sys.argv[1], sys.argv[2], sys.argv[3]
games, ms = int(sys.argv[4]), int(sys.argv[5])
seed = int(sys.argv[6]) if len(sys.argv) > 6 else 1
rng = random.Random(seed)
START = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"


def run(args):
    return subprocess.run(args, capture_output=True, text=True).stdout


def legal(fen):
    out = run([castle, "legal", fen]).strip()
    return out.replace("legal moves:", "").split()


def status(fen):
    out = run([castle, "status", fen])
    over = "over: yes" in out
    return over, out


def apply(fen, mv):
    out = run([castle, "apply", fen, mv])
    for line in out.splitlines():
        if line.startswith("position: "):
            return line[len("position: "):].strip()
    return None


def engine_move(binary, fen):
    out = subprocess.run([binary, "move", fen, str(ms)], capture_output=True, text=True,
                         timeout=ms / 1000 * 2 + 1)
    return out.stdout.strip()


score = {"A": 0, "B": 0, "draw": 0}
for g in range(games):
    fen = START
    for _ in range(rng.randint(2, 6)):
        moves = legal(fen)
        if not moves:
            break
        fen = apply(fen, rng.choice(moves))
    a_white = (g % 2 == 0)
    plies = 0
    result = None
    while True:
        over, st = status(fen)
        if over:
            text = st.lower()
            if "stalemate" in text or "draw" in text or "repetition" in text or "insufficient" in text or "fifty" in text:
                result = "draw"
            elif "white" in text and "win" in text:
                result = "A" if a_white else "B"
            elif "black" in text and "win" in text:
                result = "B" if a_white else "A"
            else:
                result = "draw"
                print("unparsed status:", st.strip().replace("\n", " | "), file=sys.stderr)
            break
        white_to_move = " w " in fen
        is_a = (white_to_move == a_white)
        mv = engine_move(eng_a if is_a else eng_b, fen)
        if mv not in legal(fen):
            result = "B" if is_a else "A"
            print(f"game {g}: illegal/no move {mv!r} from {'A' if is_a else 'B'}", file=sys.stderr)
            break
        fen = apply(fen, mv)
        plies += 1
        if plies > 400:
            result = "draw"
            break
    score[result] += 1
    print(f"game {g + 1}: {result} after {plies} plies (A white: {a_white})", flush=True)

print(f"A={score['A']} B={score['B']} draws={score['draw']}")
