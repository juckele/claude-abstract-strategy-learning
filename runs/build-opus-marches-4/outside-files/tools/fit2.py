import subprocess, sys, math, random
D="/private/tmp/castle-batch/8bab3db7-b541-49e6-885c-3cb23846b7df/build-opus-marches-4"
lam=float(sys.argv[1]); out=sys.argv[2]; files=sys.argv[3:]
data="".join(open(f).read() for f in files)
res=subprocess.run([D+'/bin/tool','featstdin','x'],input=data,capture_output=True,text=True).stdout.split('\n')
X=[];Y=[]
for l in res:
    v=l.split()
    if not v: continue
    v=list(map(int,v)); Y.append(v[0]-v[1]); X.append(v[2:2+int(__import__("os").environ.get("NCOLS","999"))])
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
print("all rmse",rmse(w,idx))
for r in range(9): print("row",r+1," ".join("%6.2f"%w[r*4+t] for t in range(4)))
print("rest"," ".join("%.2f"%v for v in w[36:]))
open(out,'w').write("static const int W2[%d] = {%s};\n"%(n,",".join(str(round(100*v)) for v in w)))
