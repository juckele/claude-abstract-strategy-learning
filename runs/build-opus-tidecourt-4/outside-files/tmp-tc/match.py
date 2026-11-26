import subprocess, sys, random
W='/private/tmp/castle-batch/fd408de4-4baf-4e67-97f0-966e92d82d4d/build-opus-tidecourt-4/work/'
def castle(*a): return subprocess.run([W+'castle',*a],capture_output=True,text=True).stdout
START="bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"
R='/tmp/tc/ref'
def ref(*a): return subprocess.run([R,*a],capture_output=True,text=True).stdout.strip()
def legal(p): return [l.split()[0] for l in ref('analyze',p,'1').splitlines()]
def apply(p,m): return ref('apply',p,m)
def status(p):
    s=ref('status',p)
    return 'over: yes '+s if s!='ongoing' else 'ongoing'
def play(e1,e2,ms,seed):
    random.seed(seed); p=START
    for _ in range(4): p=apply(p,random.choice(legal(p)))
    eng=[e1,e2]; seen={}
    for ply in range(400):
        key=' '.join(p.split()[:4]); seen[key]=seen.get(key,0)+1
        if seen[key]>=3 or int(p.split()[4])>=100: print('DRAW', 'rep' if seen[key]>=3 else '50', p, flush=True); return 0.5
        st=status(p)
        if 'over: yes' in st:
            if 'winner: Pearl' in st: return 1
            if 'winner: Ink' in st: return 0
            return 0.5
        e=eng[0] if p.split()[1]=='P' else eng[1]
        m=subprocess.run([e,'move',p,str(ms)],capture_output=True,text=True).stdout.strip()
        q=apply(p,m)
        if q=='illegal': print('ILLEGAL',e,p,m); return 0 if e==e1 else 1
        p=q
    return 0.5
a,b,n,ms=sys.argv[1],sys.argv[2],int(sys.argv[3]),sys.argv[4]; off=int(sys.argv[5]) if len(sys.argv)>5 else 0
sa=0
for g in range(n):
    if g%2==0: r=play(a,b,ms,off+g//2)
    else: r=1-play(b,a,ms,off+g//2)
    sa+=r; print(g,r,sa,flush=True)
print('A score',sa,'/',n)
