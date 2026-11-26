import glob, sys
def feats(pos):
    rows, stm = pos.split()
    rows = rows.split('/')
    f = [0.0]*37; wall = 0
    for i, row in enumerate(rows):
        y = 9 - i
        for ch in row:
            if ch == 'W': wall += y
            elif ch == 'w': wall -= 10 - y
            elif ch in 'ABCD': f[('ABCD'.index(ch))*9 + y-1] += 1
            elif ch in 'abcd': f[('abcd'.index(ch))*9 + (10-y)-1] -= 1
    f[36] = 1 if stm == 'B' else -1
    g = [[None]*9 for _ in range(9)]
    for i, row in enumerate(rows):
        for x, ch in enumerate(row): g[8-i][x] = ch
    mob = [0,0]; att = [0,0]; ext = []
    for y in range(9):
        for x in range(9):
            ch = g[y][x]
            if ch in 'ABCD': s, n = 0, 'ABCD'.index(ch)+1
            elif ch in 'abcd': s, n = 1, 'abcd'.index(ch)+1
            else: continue
            en = 'abcd' if s == 0 else 'ABCD'
            for dx, dy in ((1,0),(1,1),(0,1),(-1,1),(-1,0),(-1,-1),(0,-1),(1,-1)):
                tx, ty = x+dx*n, y+dy*n
                if not (0 <= tx < 9 and 0 <= ty < 9): continue
                if any(g[y+dy*i][x+dx*i] != '.' for i in range(1, n)): continue
                c = g[ty][tx]
                if c == '.': mob[s] += 1
                elif c in en: mob[s] += 1; att[1-s] += 1
    sg = 1 if stm == 'B' else -1
    ext = [mob[0]-mob[1], sg*att[0 if stm=='B' else 1]]
    f += ext
    return f, wall
X=[];Y=[]
for fn in glob.glob(sys.argv[1]):
    L = open(fn).read().split('\n')
    L = [l for l in L if l]
    if not L or not L[-1].startswith('RESULT'): continue
    res = int(L[-1].split()[1])
    for l in L[:-1]:
        f, w = feats(l); X.append(f); Y.append(res - w - sum(f[k*9+r]*(r+1) for k in range(4) for r in range(9)))
n = 39; lam = 30.0
A = [[0.0]*n for _ in range(n)]; b = [0.0]*n
for f, y in zip(X, Y):
    nz = [i for i in range(n) if f[i]]
    for i in nz:
        b[i] += f[i]*y
        for j in nz: A[i][j] += f[i]*f[j]
for i in range(n): A[i][i] += lam
# solve
M = [A[i][:] + [b[i]] for i in range(n)]
for c in range(n):
    p = max(range(c, n), key=lambda r: abs(M[r][c])); M[c], M[p] = M[p], M[c]
    for r in range(n):
        if r != c:
            fac = M[r][c]/M[c][c]
            for k in range(c, n+1): M[r][k] -= fac*M[c][k]
w = [M[i][n]/M[i][i] for i in range(n)]
err = sum((sum(a*c for a, c in zip(f, w)) - y)**2 for f, y in zip(X, Y))/len(Y)
print('rmse', err**0.5, 'N', len(Y))
for k in range(4):
    for r in range(9): w[k*9+r] += r+1
for k in range(4):
    print("n=%d" % (k+1), " ".join("%5.2f" % w[k*9+r] for r in range(9)))
print("tempo %.2f" % w[36], "ext", w[37:])
with open("weights.h", "w") as o:
    o.write("static const int TW[4][9] = {\n")
    for k in range(4): o.write("{" + ",".join(str(int(round(100*w[k*9+r]))) for r in range(9)) + "},\n")
    o.write("};\nstatic const int TEMPO = %d;\n" % int(round(100*w[36])))
    o.write("static const int MOBW = %d;\nstatic const int ATTW = %d;\n" % (int(round(100*w[37])), int(round(100*w[38]))))
