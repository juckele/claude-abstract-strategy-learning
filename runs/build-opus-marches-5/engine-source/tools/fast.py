# fast local rules for match play (engine moves are trusted)
def parse(pos):
    rows, side = pos.split()
    g = {}
    for i, row in enumerate(rows.split('/')):
        r = 9 - i
        for c, ch in enumerate(row): g[(r, c)] = ch
    return g, side
def unparse(g, side):
    return '/'.join(''.join(g[(r, c)] for c in range(9)) for r in range(9, 0, -1)) + ' ' + side
def sq(s): return (int(s[1:]), ord(s[0]) - 97)
def apply(pos, m):
    g, side = parse(pos)
    if m != 'pass':
        if m.endswith('#'):
            f = sq(m[:-1]); g[f] = 'W' if g[f].isupper() else 'w'
        else:
            a, b = m.split('-'); f, t = sq(a), sq(b)
            ch = g[f]; g[f] = '.'
            n = 'abcd'.index(ch.lower())  # n = marches-1 after
            if n == 0: nc = 'w'
            else: nc = 'abcd'[n - 1]
            g[t] = nc.upper() if ch.isupper() else nc
    return unparse(g, 'R' if side == 'B' else 'B')
def status(pos):
    g, side = parse(pos)
    troops = sum(1 for v in g.values() if v in 'ABCDabcd')
    b = sum(r for (r, c), v in g.items() if v == 'W')
    rd = sum(10 - r for (r, c), v in g.items() if v == 'w')
    return {"over": "yes" if troops == 0 else "no", "score": f"Blue {b}, Red {rd}"}
