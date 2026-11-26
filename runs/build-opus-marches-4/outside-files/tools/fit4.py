import subprocess, sys, math, random
D="/private/tmp/castle-batch/8bab3db7-b541-49e6-885c-3cb23846b7df/build-opus-marches-4"
lam=float(sys.argv[1]); out=sys.argv[2]; files=sys.argv[3:]
data="".join(open(f).read() for f in files)
res=subprocess.run([D+'/bin/tool','featstdin','x'],input=data,capture_output=True,text=True).stdout.split('\n')
X=[];Y=[]
import os
K=int(os.environ.get('K','56'))
for l in res:
    v=l.split()
    if not v: continue
    v=list(map(int,v)); p=v[-1]/36.0
    f=v[2:2+K]
    X.append([a*p for a in f]+[a*(1-p) for a in f]); Y.append(v[0]-v[1])
n=len(X[0])
idx=list(range(len(X))); random.Random(1).shuffle(idx); test=set(idx[:len(idx)//10])
def solve(train):
    A=[[0.0]*n for _ in range(n)]; b=[0.0]*n
    for k in train:
        x,y=X[k],Y[k]
        nz=[(i,v) for i,v in enumerate(x) if v]
        for i,vi in nz:
            b[i]+=vi*y
            Ai=A[i]
            for j,vj in nz: Ai[j]+=vi*vj
    for i in range(n): A[i][i]+=lam
    M=[A[i]+[b[i]] for i in range(n)]
    for c in range(n):
        pr=max(range(c,n),key=lambda r:abs(M[r][c])); M[c],M[pr]=M[pr],M[c]
        for r in range(n):
            if r!=c and M[r][c]:
                f=M[r][c]/M[c][c]; M[r]=[a-f*bb for a,bb in zip(M[r],M[c])]
    return [M[i][n]/M[i][i] for i in range(n)]
def rmse(w,ks): return math.sqrt(sum((sum(a*c for a,c in zip(X[k],w))-Y[k])**2 for k in ks)/len(ks))
w=solve([k for k in idx if k not in test])
print("samples",len(X),"test rmse",rmse(w,list(test)))
w=solve(idx)
open(out,'w').write("static const int W4O[%d] = {%s};\nstatic const int W4E[%d] = {%s};\n"%(K,",".join(str(round(100*v)) for v in w[:K]),K,",".join(str(round(100*v)) for v in w[K:])))
