import sys, subprocess, os
QUIET = os.environ.get('QUIET') == '1'
files = sys.argv[1:-1]; out = sys.argv[-1]
pos, ys = [], []
for fn in files:
    for line in open(fn):
        p, d = line.rstrip('\n').split('\t'); pos.append(p); ys.append(float(d))
feat = subprocess.run(['./engine', 'features'], input='\n'.join(pos) + '\n', capture_output=True, text=True).stdout.split('\n')
NF = int(os.environ.get('NF', '100'))
A = [[0.0]*(NF+1) for _ in range(NF+1)]; b = [0.0]*(NF+1)
rows = []
for line, y in zip(feat, ys):
    v = line.split()
    if not v: continue
    if QUIET and v[0] == '1': continue
    v = v[1:]; w = float(v[0]); x = [float(t) for t in v[1:]] + [1.0]
    t = y - w
    rows.append((x, t))
    nz = [(i, xi) for i, xi in enumerate(x) if xi]
    for i, xi in nz:
        b[i] += xi * t
        Ai = A[i]
        for j, xj in nz: Ai[j] += xi * xj
n = NF + 1
for i in range(n): A[i][i] += 5.0
# gaussian elimination
M = [A[i][:] + [b[i]] for i in range(n)]
for c in range(n):
    pr = max(range(c, n), key=lambda r: abs(M[r][c])); M[c], M[pr] = M[pr], M[c]
    for r in range(n):
        if r != c and M[r][c]:
            f = M[r][c] / M[c][c]
            M[r] = [a - f * bb for a, bb in zip(M[r], M[c])]
wts = [M[i][n] / M[i][i] for i in range(n)]
sse = sum((t - sum(a*c for a, c in zip(x, wts)))**2 for x, t in rows); sst = sum(t*t for _, t in rows)
print("R2-ish", 1 - sse/sst, "rmse", (sse/len(rows))**0.5)
for nn in range(4): print("n", nn+1, [round(wts[nn*9+r]*100) for r in range(9)])
print("b-r", [round(w*100) for w in wts[36:40]], "att stm/opp", round(wts[40]*100), round(wts[41]*100), "stm", round(wts[42]*100), "icpt", round(wts[NF]*100), "extra", [round(w*100) for w in wts[43:NF]])
open(out, 'w').write(' '.join(str(round(w*100)) for w in wts[:NF]) + '\n')
