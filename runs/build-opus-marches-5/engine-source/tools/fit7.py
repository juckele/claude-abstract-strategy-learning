import sys, math, random
PRIOR = [197,596,754,846,849,885,956,1095,1166,634,769,662,701,904,992,910,1031,1071,699,785,390,520,1039,1008,910,1040,1170,353,470,390,520,650,780,910,1040,1170]
DIRS = [(1,0),(1,1),(0,1),(-1,1),(-1,0),(-1,-1),(0,-1),(1,-1)]
USE_ADV = int(sys.argv[2])
NF = 103
w0 = [0.0]*NF
for n in range(4):
    for r in range(9): w0[r*4+n] = PRIOR[n*9+r] / 100
w0[36] = 3.31
for i, v in enumerate([-37,30,-43,112,-65,-97,-61,-150]): w0[37+i] = v/100
for i, v in enumerate([20,64,30,273,-36,-21,4,109,10,-52,-14,43]): w0[53+i] = v/100
w0[65] = -4.02; w0[66] = -3.23
def feats(pos):
    board, side = pos.split()
    g = {}
    for i, row in enumerate(board.split('/')):
        for c, ch in enumerate(row): g[(9 - i, c)] = ch
    x = {}; wall = 0
    def add(j, a): x[j] = x.get(j, 0) + a
    for (r, c), ch in g.items():
        if ch == 'W': wall += r
        elif ch == 'w': wall -= 10 - r
        elif ch in 'ABCDabcd':
            blue = ch.isupper(); n = 'abcd'.index(ch.lower()) + 1
            rr = r if blue else 10 - r; s = 1 if blue else -1
            add((rr - 1) * 4 + n - 1, s)
            if USE_ADV:
                fwd = 1 if blue else -1
                adv = 0; mob = 0
                for dr, dc in DIRS:
                    tr, tc = r + dr * n, c + dc * n
                    if not (1 <= tr <= 9 and 0 <= tc <= 8): continue
                    if any(g[(r + dr * k, c + dc * k)] != '.' for k in range(1, n)): continue
                    t = g[(tr, tc)]
                    if t in 'Ww' or (t != '.' and t.isupper() == blue): continue
                    mob += 1
                    if dr == fwd: adv += 1
                if not adv: add(37 + n - 1, s)
                if USE_ADV == 3:
                    add(53 + n - 1, s * adv)
                    if c in (0, 8): add(57 + n - 1, s)
                    if c in (1, 7): add(61 + n - 1, s)
                if mob == 0: add(41 + n - 1, s)
    x[36] = 1 if side == 'B' else -1
    nt = sum(1 for v in g.values() if v in 'ABCDabcd')
    td = sum(1 for v in g.values() if v in 'ABCD') - sum(1 for v in g.values() if v in 'abcd')
    late = 1 - nt / 36
    x[65] = x[36] * late; x[66] = td * late
    for j in range(36):
        if j in x: x[67 + j] = x[j] * late
    if USE_ADV == 2:
        att = set()
        for (r, c), ch in g.items():
            if ch not in 'ABCDabcd': continue
            blue = ch.isupper(); n = 'abcd'.index(ch.lower()) + 1
            for dr, dc in DIRS:
                tr, tc = r + dr * n, c + dc * n
                if not (1 <= tr <= 9 and 0 <= tc <= 8): continue
                t = g[(tr, tc)]
                if t not in 'ABCDabcd' or t.isupper() == blue: continue
                if any(g[(r + dr * k, c + dc * k)] != '.' for k in range(1, n)): continue
                att.add((tr, tc))
        stm_blue = side == 'B'
        for (r, c) in att:
            ch = g[(r, c)]; blue = ch.isupper(); n = 'abcd'.index(ch.lower()) + 1
            s = 1 if blue else -1
            if blue == stm_blue: add(45 + n - 1, s)   # own troop attacked, own move
            else: add(49 + n - 1, s)                 # troop attacked, enemy to move
    return x, wall
data = []
for fn in sys.argv[3:]:
    for line in open(fn):
        pos, d = line.strip().split('|')
        x, wall = feats(pos); data.append((x, int(d) - wall))
random.seed(1); random.shuffle(data)
ntest = len(data) // 10
test, train = data[:ntest], data[ntest:]
lam = float(sys.argv[1]); K = NF
A = [[0.0]*K for _ in range(K)]; b = [0.0]*K
for x, y in train:
    it = list(x.items())
    for i, a in it:
        b[i] += a * y
        for j, c in it: A[i][j] += a * c
for i in range(K): A[i][i] += lam; b[i] += lam * w0[i]
M = [A[i][:] + [b[i]] for i in range(K)]
for c in range(K):
    p = max(range(c, K), key=lambda r: abs(M[r][c])); M[c], M[p] = M[p], M[c]
    for r in range(K):
        if r != c and M[r][c]:
            fct = M[r][c] / M[c][c]; M[r] = [u - fct * v for u, v in zip(M[r], M[c])]
w = [M[i][K] / M[i][i] for i in range(K)]
def rmse(ds, ww): return math.sqrt(sum((y - sum(ww[j] * a for j, a in x.items()))**2 for x, y in ds) / len(ds))
print("n", len(data), "test rmse fit", rmse(test, w), "prior", rmse(test, w0))
for r in range(9): print(r + 1, ' '.join(f"{w[r*4+k]:6.2f}" for k in range(4)))
print("stm", round(w[36], 2), "noadv", [round(v, 2) for v in w[37:41]], "nomob", [round(v, 2) for v in w[41:45]])
print("FWD", [round(v, 2) for v in w[53:57]], "EDGE", [round(v, 2) for v in w[57:65]])
print("LATE stm", round(w[65], 2), "troopdiff", round(w[66], 2))
print("LTAB", ','.join(str(int(round(w[67+r*4+k]*100))) for k in range(4) for r in range(9)))
print("ATT", [round(v, 2) for v in w[45:53]])
print("TAB", ','.join(str(int(round(w[r*4+k]*100))) for k in range(4) for r in range(9)), "STM", int(round(w[36]*100)),
      "ADV", ','.join(str(int(round(v*100))) for v in w[37:45]), "FWD", ','.join(str(int(round(v*100))) for v in w[53:65]))
