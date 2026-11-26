# usage: match.py engA engB games ms  -- plays pairs with colors swapped, from random-ish openings
import subprocess, random, sys
from concurrent.futures import ThreadPoolExecutor
W="/private/tmp/castle-batch/8bab3db7-b541-49e6-885c-3cb23846b7df/build-opus-marches-4/work"
A,B,G,MS=sys.argv[1],sys.argv[2],int(sys.argv[3]),sys.argv[4]
def run(*a): return subprocess.run(a,capture_output=True,text=True,cwd=W).stdout
start="ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B"
def apply(pos,m):
    out=run('./castle','apply',pos,m)
    return out.split('\n')[0].replace('position: ','').strip(), out
def opening(seed):
    r=random.Random(seed); pos=start
    for i in range(2):
        ms=run('./castle','legal',pos).replace('legal moves:','').split()
        ms=[m for m in ms if '#' not in m]
        pos,_=apply(pos,r.choice(ms))
    return pos
def game(args):
    seed,swap=args
    pos=opening(seed)
    eng={'B':A,'R':B} if not swap else {'B':B,'R':A}
    while True:
        side=pos.split()[1]
        e=eng[side]; ms=MS
        if ':' in e: e,ms=e.split(':')
        m=run(e,'move',pos,ms).strip()
        pos,out=apply(pos,m)
        if 'error' in out or 'illegal' in out: return (seed,swap,'ERR '+out)
        if 'over: yes' in out:
            sc=[l for l in out.split('\n') if l.startswith('score')][0]
            win='B' if 'winner: Blue' in out else 'R'
            import re
            b,r=map(int,re.findall(r'\d+',sc))
            ma=(b-r) if eng['B']==A else (r-b)
            return (seed,swap,win,eng[win]==A,sc,ma)
jobs=[(s,sw) for s in range(G//2) for sw in (0,1)]
wa=0;tm=0
with ThreadPoolExecutor(8) as ex:
    for r in ex.map(game,jobs):
        print(r, flush=True)
        if len(r)>3 and r[3]: wa+=1
        if len(r)>5: tm+=r[5]
print("A wins",wa,"of",len(jobs),"margin",tm/len(jobs))
