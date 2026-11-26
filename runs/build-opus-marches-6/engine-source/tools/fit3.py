import sys, random, glob
sys.argv_saved = sys.argv; sys.path.insert(0, 'tools')
import fit2
G = []
for fn in glob.glob('lab/*.lab'):
    for l in open(fn):
        l = l.strip()
        if '|' not in l: continue
        p, s = l.split('|'); s = s.strip()
        if not s: continue
        v = int(s)
        if v > 30000: v -= 30001
        elif v < -30000: v += 30001
        if p.split()[1] == 'R': v = -v
        G.append((v, [p]))
random.seed(1); random.shuffle(G)
pst = 1; lam = float(sys.argv[1])
if len(sys.argv) > 2:
    k = len(G)//5
    tr, te = fit2.build(G[k:], pst), fit2.build(G[:k], pst)
    w = fit2.solve(tr, lam)
    print("train", fit2.rmse(tr, w), "test", fit2.rmse(te, w), "zero", fit2.rmse(te, [0]*fit2.N))
    sys.exit()
D = fit2.build(G, pst); w = fit2.solve(D, lam)
print("rmse", fit2.rmse(D, w))
N = fit2.N; NT = fit2.NT; PH0 = fit2.PH0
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
print("tempo", w[N-1])
