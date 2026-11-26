import subprocess, sys
from concurrent.futures import ThreadPoolExecutor
W="/private/tmp/castle-batch/8bab3db7-b541-49e6-885c-3cb23846b7df/build-opus-marches-4/work"
rows=[l.strip().rsplit('|',1) for f in sys.argv[1:] for l in open(f) if '|' in l]
def feat(p): return subprocess.run([W+'/engine','feat',p],capture_output=True,text=True).stdout.split()
with ThreadPoolExecutor(8) as ex: F=list(ex.map(feat,[r[0] for r in rows]))
X=[];Y=[]
for (p,d),f in zip(rows,F):
    f=list(map(int,f)); X.append(f[1:]); Y.append(int(d)-f[0])
n=len(X[0]); lam=float(5)
A=[[0.0]*n for _ in range(n)]; b=[0.0]*n
for x,y in zip(X,Y):
    nz=[(i,v) for i,v in enumerate(x) if v]
    for i,vi in nz:
        b[i]+=vi*y
        for j,vj in nz: A[i][j]+=vi*vj
for i in range(n): A[i][i]+=lam
# gaussian elimination
M=[A[i]+[b[i]] for i in range(n)]
for c in range(n):
    pr=max(range(c,n),key=lambda r:abs(M[r][c])); M[c],M[pr]=M[pr],M[c]
    for r in range(n):
        if r!=c and M[r][c]:
            fct=M[r][c]/M[c][c]; M[r]=[a-fct*bb for a,bb in zip(M[r],M[c])]
w=[M[i][n]/M[i][i] for i in range(n)]
print("samples",len(X))
for r in range(9): print("row",r+1," ".join("%6.2f"%w[r*4+t] for t in range(4)))
print("reach gain per t"," ".join("%6.2f"%w[36+t] for t in range(4)))
print("blocked per t"," ".join("%6.2f"%w[40+t] for t in range(4)))
print("tempo %.2f"%w[44])
import math
err=sum((sum(a*c for a,c in zip(x,w))-y)**2 for x,y in zip(X,Y))/len(X)
print("rmse",math.sqrt(err))
open('/private/tmp/castle-batch/8bab3db7-b541-49e6-885c-3cb23846b7df/build-opus-marches-4/tools/w.txt','w').write(" ".join("%.4f"%v for v in w))
