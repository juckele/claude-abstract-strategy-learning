import subprocess, random, sys, collections
from concurrent.futures import ThreadPoolExecutor
T='/tmp/tcscripts/engine_tool'
A,Bn,G,MS=sys.argv[1],sys.argv[2],int(sys.argv[3]),sys.argv[4]
TH=int(sys.argv[5]) if len(sys.argv)>5 else 4
def run(*a): return subprocess.run(list(a),capture_output=True,text=True).stdout.strip()
START="bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"
def play(gi):
    rnd=random.Random(1000+gi//2); p=START
    for _ in range(4): p=run(T,'apply',p,rnd.choice(run(T,'legal',p,'1').split()))
    white = A if gi%2==0 else Bn; black = Bn if gi%2==0 else A
    seen=collections.Counter()
    for ply in range(400):
        st=run(T,'status',p,'1')
        if st.startswith('over'):
            if 'draw' in st: return 0.5
            return 1.0 if (('Pearl' in st)==(white==A)) else 0.0
        k=' '.join(p.split()[:4]); seen[k]+=1
        if seen[k]>=3: return 0.5
        eng = white if p.split()[1]=='P' else black
        mv=run(eng,'move',p,MS)
        q=run(T,'apply',p,mv)
        if q=='illegal' or not q: print("illegal",eng,p,mv,flush=True); return 0.0 if eng==A else 1.0
        p=q
    return 0.5
with ThreadPoolExecutor(TH) as ex: res=list(ex.map(play,range(G)))
print(A.split('/')[-1],"vs",Bn.split('/')[-1],"score",sum(res),"/",G,"draws",res.count(0.5))
