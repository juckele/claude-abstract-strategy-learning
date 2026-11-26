import sys, math
K = 37
A = [[0.0]*K for _ in range(K)]; bvec = [0.0]*K
data = []
for fn in sys.argv[1:]:
    for line in open(fn):
        pos, d = line.strip().split('|'); d = int(d)
        board, side = pos.split()
        x = {}; wall = 0
        for i, row in enumerate(board.split('/')):
            r = 9 - i
            for ch in row:
                if ch == 'W': wall += r
                elif ch == 'w': wall -= 10 - r
                elif ch in 'ABCD':
                    j = (r - 1) * 4 + 'ABCD'.index(ch); x[j] = x.get(j, 0) + 1
                elif ch in 'abcd':
                    j = (10 - r - 1) * 4 + 'abcd'.index(ch); x[j] = x.get(j, 0) - 1
        x[36] = 1 if side == 'B' else -1
        y = d - wall
        data.append((x, y))
        items = list(x.items())
        for i, a in items:
            bvec[i] += a * y
            for j, c in items: A[i][j] += a * c
lam = 20.0
w0 = [1.3 * (j // 4 + 1) for j in range(36)] + [0.0]
for i in range(K): A[i][i] += lam; bvec[i] += lam * w0[i]
# gaussian elimination
M = [A[i][:] + [bvec[i]] for i in range(K)]
for c in range(K):
    p = max(range(c, K), key=lambda r: abs(M[r][c])); M[c], M[p] = M[p], M[c]
    for r in range(K):
        if r != c and M[r][c]:
            f = M[r][c] / M[c][c]
            M[r] = [a - f * b for a, b in zip(M[r], M[c])]
w = [M[i][K] / M[i][i] for i in range(K)]
def rmse(fn):
    return math.sqrt(sum((y - sum(fn(j) * a for j, a in x.items()))**2 for x, y in data) / len(data))
print("n", len(data), "rmse fit", rmse(lambda j: w[j]), "rmse 1.3*row", rmse(lambda j: 0 if j == 36 else 1.3 * (j // 4 + 1)), "rmse row", rmse(lambda j: 0 if j == 36 else (j // 4 + 1)))
print("rel row:  n=1    n=2    n=3    n=4")
for r in range(9): print(r + 1, ' '.join(f"{w[r*4+k]:6.2f}" for k in range(4)))
print("stm", w[36])
print("C table:", ','.join(str(int(round(w[r*4+k]*100))) for k in range(4) for r in range(9)))
