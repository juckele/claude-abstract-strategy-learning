import glob, sys, random
# features: troop (n,r,mc) 180 ; wall (r,mc) 45 ; tempo 1
NT = 180; NWL = 45; NPH = 36; N = NT + NWL + NPH + 1
PH0 = NT + NWL
def feats(pos, pst):
    rows, stm = pos.split(); rows = rows.split('/')
    f = {}; wall = 0; prior = 0
    def add(i, v): f[i] = f.get(i, 0) + v
    nb = sum(r.count(c) for r in rows for c in 'ABCD'); nr = sum(r.count(c) for r in rows for c in 'abcd')
    for i, row in enumerate(rows):
        y = 9 - i
        for x, ch in enumerate(row):
            mc = min(x, 8 - x) if pst else 0
            if ch == 'W': wall += y; add(NT + (y-1)*5 + mc, 1)
            elif ch == 'w': wall -= 10 - y; add(NT + (9-y)*5 + mc, -1)
            elif ch in 'ABCD': add(('ABCD'.index(ch))*45 + (y-1)*5 + mc, 1); prior += y; add(PH0 + 'ABCD'.index(ch)*9 + y-1, (18-nr)/18.0)
            elif ch in 'abcd': add(('abcd'.index(ch))*45 + (9-y)*5 + mc, -1); prior -= 10 - y; add(PH0 + 'abcd'.index(ch)*9 + 9-y, -(18-nb)/18.0)
    add(N-1, 1 if stm == 'B' else -1)
    return f, wall + prior
def load(pat):
    G = []
    for fn in glob.glob(pat):
        L = [l for l in open(fn).read().split('\n') if l]
        if not L or not L[-1].startswith('RESULT'): continue
        G.append((int(L[-1].split()[1]), L[:-1]))
    return G
def build(G, pst):
    D = []
    for res, ps in G:
        for p in ps:
            f, base = feats(p, pst); D.append((f, res - base))
    return D
def solve(D, lam):
    A = [[0.0]*N for _ in range(N)]; b = [0.0]*N
    for f, y in D:
        it = list(f.items())
        for i, v in it:
            b[i] += v*y; Ai = A[i]
            for j, u in it: Ai[j] += v*u
    for i in range(N): A[i][i] += lam
    M = [A[i] + [b[i]] for i in range(N)]
    for c in range(N):
        p = max(range(c, N), key=lambda r: abs(M[r][c])); M[c], M[p] = M[p], M[c]
        pc = M[c]; inv = 1.0/pc[c]
        for r in range(N):
            if r != c and M[r][c] != 0.0:
                fac = M[r][c]*inv; Mr = M[r]
                for k in range(c, N+1): Mr[k] -= fac*pc[k]
    return [M[i][N]/M[i][i] for i in range(N)]
def rmse(D, w):
    return (sum((sum(w[i]*v for i, v in f.items()) - y)**2 for f, y in D)/len(D))**0.5
if __name__ == "__main__":
    G = []
    for pat in sys.argv[1].split(','): G += load(pat)
    random.seed(1); random.shuffle(G)
    lam = float(sys.argv[3]) if len(sys.argv) > 3 else 20
    pst = int(sys.argv[2])
    if len(sys.argv) > 4:  # holdout eval
        k = len(G)//5
        tr, te = build(G[k:], pst), build(G[:k], pst)
        w = solve(tr, lam)
        print("pst", pst, "lam", lam, "train", rmse(tr, w), "test", rmse(te, w), "zero", rmse(te, [0]*N))
        sys.exit()
    D = build(G, pst); w = solve(D, lam)
    print("rmse", rmse(D, w))
    with open("weights.h", "w") as o:
        o.write("static const int TPST[4][9][5] = {\n")
        for n in range(4):
            o.write("{" + ",".join("{" + ",".join(str(int(round(100*(r+1 + w[n*45+r*5+c])))) for c in range(5)) + "}" for r in range(9)) + "},\n")
        o.write("};\nstatic const int WPST[9][5] = {\n")
        o.write(",".join("{" + ",".join(str(int(round(100*(r+1 + w[NT+r*5+c])))) for c in range(5)) + "}" for r in range(9)))
        o.write("};\nstatic const int TPH[4][9] = {\n")
        for n in range(4): o.write("{" + ",".join(str(int(round(100*w[PH0+n*9+r]))) for r in range(9)) + "},\n")
        o.write("};\nstatic const int TEMPO = %d;\n" % int(round(100*w[N-1])))
    for n in range(4):
        print("n=%d" % (n+1), " ".join("%5.2f" % (r+1+w[n*45+r*5]) for r in range(9)))
    for n in range(4): print("ph n=%d" % (n+1), " ".join("%5.2f" % (w[PH0+n*9+r]) for r in range(9)))
    print("walls", " ".join("%5.2f" % (w[NT+r*5]) for r in range(9)))
