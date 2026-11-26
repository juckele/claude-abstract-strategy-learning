import subprocess, random, sys, re
from concurrent.futures import ThreadPoolExecutor
W="/private/tmp/castle-batch/8bab3db7-b541-49e6-885c-3cb23846b7df/build-opus-marches-4/work"
ENG,G,MS,OUT,SEED=sys.argv[1],int(sys.argv[2]),sys.argv[3],sys.argv[4],int(sys.argv[5])
def run(*a): return subprocess.run(a,capture_output=True,text=True,cwd=W).stdout
start="ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B"
def game(seed):
    r=random.Random(seed); pos=start; ps=[]; n=0
    while True:
        ps.append(pos)
        if n<2 or r.random()<0.04:
            ms=run('./engine','legal',pos).split()
            m=r.choice(ms)
        else:
            m=run(ENG,'move',pos,MS).strip()
        out=run('./castle','apply',pos,m); n+=1
        pos=out.split('\n')[0].replace('position: ','').strip()
        if 'over: yes' in out:
            b,rr=map(int,re.findall(r'\d+',[l for l in out.split('\n') if l.startswith('score')][0]))
            return [(p,b-rr) for p in ps]
with ThreadPoolExecutor(8) as ex, open(OUT,'w') as f:
    for res in ex.map(game,range(SEED,SEED+G)):
        for p,d in res: f.write("%s|%d\n"%(p,d))
        f.flush()
