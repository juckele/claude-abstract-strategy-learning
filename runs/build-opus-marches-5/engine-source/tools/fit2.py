import sys, math, random
# phase-split fit: features j in [0,36) troop table, 36 stm; each duplicated for early (f) / late (1-f)
PRIOR = [181,422,359,521,554,817,788,850,874,201,585,280,517,656,679,910,866,829,504,366,390,520,830,912,910,1040,1170,284,513,390,520,650,780,910,1040,1170]
# PRIOR layout: n-major (n=1..4), row 1..9 ; feature index j = (r-1)*4 + (n-1)
w0b = [0.0]*37
for n in range(4):
    for r in range(9): w0b[r*4+n] = PRIOR[n*9+r] / 100
w0b[36] = 0.87
K = 74
w0 = w0b + w0b
def feats(pos):
    board, side = pos.split()
    x = {}; wall = 0; nt = 0
    for i, row in enumerate(board.split('/')):
        r = 9 - i
        for ch in row:
            if ch == 'W': wall += r
            elif ch == 'w': wall -= 10 - r
            elif ch in 'ABCD':
                j = (r - 1) * 4 + 'ABCD'.index(ch); x[j] = x.get(j, 0) + 1; nt += 1
            elif ch in 'abcd':
                j = (10 - r - 1) * 4 + 'abcd'.index(ch); x[j] = x.get(j, 0) - 1; nt += 1
    x[36] = 1 if side == 'B' else -1
    f = nt / 36
    out = {}
    for j, a in x.items():
        out[j] = a * f; out[37 + j] = a * (1 - f)
    return out, wall
data = []
for fn in sys.argv[2:]:
    for line in open(fn):
        pos, d = line.strip().split('|')
        x, wall = feats(pos); data.append((x, int(d) - wall))
random.seed(1); random.shuffle(data)
ntest = len(data) // 10
test, train = data[:ntest], data[ntest:]
lam = float(sys.argv[1])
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
print("n", len(data), "test rmse fit", rmse(test, w), "prior", rmse(test, w0), "train", rmse(train, w))
for ph, off in (("early", 0), ("late", 37)):
    print(ph, "stm", round(w[off+36], 2))
    for r in range(9): print(r + 1, ' '.join(f"{w[off+r*4+k]:6.2f}" for k in range(4)))
def tab(off): return ','.join(str(int(round(w[off+r*4+k]*100))) for k in range(4) for r in range(9))
print("EARLY", tab(0), int(round(w[36]*100)))
print("LATE", tab(37), int(round(w[73]*100)))
