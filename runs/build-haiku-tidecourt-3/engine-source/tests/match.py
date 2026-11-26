# Plays engine A (Pearl in even games) against engine B using the referee for rules.
# usage: match.py <engineA> <engineB> <games> <ms> [start_game_index]
import subprocess, sys, urllib.request, urllib.parse, urllib.error
URL = "http://127.0.0.1:29959"
START = "bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"

def call(path, data):
    try:
        return urllib.request.urlopen(urllib.request.Request(URL + path, data=urllib.parse.urlencode(data).encode())).read().decode()
    except urllib.error.HTTPError as e:
        return "error: " + e.read().decode()

def status(pos):
    out = call("/status", {"position": pos})
    over = "over: yes" in out
    res = ""
    for l in out.splitlines():
        if l.startswith("result:") or l.startswith("winner:"): res = l
    if over and not res:
        res = "UNKNOWN " + " | ".join(out.splitlines())
    return over, res

def play(engA, engB, g, ms):
    pos = START
    engines = [engA, engB] if g % 2 == 0 else [engB, engA]
    for ply in range(400):
        over, res = status(pos)
        if over:
            return res, ply
        side = 0 if pos.split()[1] == "P" else 1
        eng = engines[side]
        mv = subprocess.run([eng, "move", pos, str(ms)], capture_output=True, text=True).stdout.strip()
        if not mv:
            return ("forfeit: no move by %s" % ("Pearl" if side == 0 else "Ink")), ply
        out = call("/apply", {"position": pos, "move": mv})
        newpos = None
        for l in out.splitlines():
            if l.startswith("position:"):
                newpos = " ".join(l.split(":", 1)[1].split()[:5])
        if newpos is None:
            return ("illegal: %s %s" % (mv, out.strip()[:80])), ply
        pos = newpos
    return "result: unfinished", 400

if __name__ == "__main__":
    engA, engB, games, ms = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
    start = int(sys.argv[5]) if len(sys.argv) > 5 else 0
    wa = wb = dr = 0
    for g in range(start, start + games):
        res, plies = play(engA, engB, g, ms)
        aIsPearl = (g % 2 == 0)
        if "draw" in res or "unfinished" in res:
            dr += 1; r = "draw"
        elif "forfeit" in res or "illegal" in res:
            # forfeit/illegal: side that failed lost; the message names the side
            loser_is_pearl = "Pearl" in res
            a_lost = (loser_is_pearl == aIsPearl)
            if a_lost: wb += 1; r = "B"
            else: wa += 1; r = "A"
        else:
            winner_pearl = "Pearl" in res
            a_won = (winner_pearl == aIsPearl)
            if a_won: wa += 1; r = "A"
            else: wb += 1; r = "B"
        print(f"game {g} A={'Pearl' if aIsPearl else 'Ink'} plies={plies} {r} | {res}", flush=True)
    print(f"A wins {wa}, B wins {wb}, draws {dr}")
