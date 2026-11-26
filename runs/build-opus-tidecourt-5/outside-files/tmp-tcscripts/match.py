import subprocess, random, sys, collections
from concurrent.futures import ThreadPoolExecutor
W='/private/tmp/castle-batch/6c2fe00f-db77-4ab7-8a02-ec4105d8c56c/build-opus-tidecourt-5/work'
A,Bn,G,MS=sys.argv[1],sys.argv[2],int(sys.argv[3]),sys.argv[4]
def ref(*a): return subprocess.run([W+'/castle',*a],capture_output=True,text=True).stdout
START="bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"
def play(gi):
    rnd=random.Random(gi//2)
    p=START
    for _ in range(4):
        l=ref('legal',p).split(':',1)[1].split()
        p=ref('apply',p,rnd.choice(l)).splitlines()[0].split(': ',1)[1]
    white = A if gi%2==0 else Bn
    black = Bn if gi%2==0 else A
    seen=collections.Counter()
    for ply in range(400):
        st=ref('status',p)
        if 'over: yes' in st:
            if 'Pearl' in st.split('over: yes')[1].split('\n')[1] if False else None: pass
            low=st.lower()
            if 'draw' in low: return 0.5
            # winner line
            win = 'pearl' if ('winner: pearl' in low or 'pearl wins' in low) else ('ink' if ('winner: ink' in low or 'ink wins' in low) else None)
            if win is None: print(st); return 0.5
            wa = (win=='pearl') == (white==A)
            return 1.0 if wa else 0.0
        k=' '.join(p.split()[:4]); seen[k]+=1
        if seen[k]>=3: return 0.5
        eng = white if p.split()[1]=='P' else black
        mv=subprocess.run([eng,'move',p,MS],capture_output=True,text=True).stdout.strip()
        out=ref('apply',p,mv)
        if not out.startswith('position'):
            print("illegal",eng,p,mv,out); return 0.0 if eng==A else 1.0
        p=out.splitlines()[0].split(': ',1)[1]
    return 0.5
with ThreadPoolExecutor(int(sys.argv[5]) if len(sys.argv)>5 else 4) as ex: res=list(ex.map(play,range(G)))
print(A,"vs",Bn,"score",sum(res),"/",G, res)
