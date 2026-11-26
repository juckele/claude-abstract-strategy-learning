import subprocess, random, sys
W='/private/tmp/castle-batch/dff5b88e-c3c0-44e6-9227-488205dca7f7/build-opus-tidecourt-6/work'
A,B,N,MS=sys.argv[1],sys.argv[2],int(sys.argv[3]),sys.argv[4]
def ref(*a): return subprocess.run([W+'/castle',*a],capture_output=True,text=True).stdout
def legal(p): return subprocess.run([W+'/engine','legal',p,'1'],capture_output=True,text=True).stdout.split()
random.seed(int(sys.argv[5]) if len(sys.argv)>5 else 7)
score={A:0,B:0}
for g in range(N):
    if g%2==0:
        pos="bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"
        for i in range(4):
            pos=ref('apply',pos,random.choice(legal(pos))).splitlines()[0].split(':',1)[1].strip()
        start=pos
    pos=start
    eng=[A,B] if g%2==0 else [B,A]
    res=None
    for ply in range(400):
        st=ref('status',pos)
        if 'over: yes' in st:
            res=st; break
        e=eng[ply%2]
        mv=subprocess.run([e,'move',pos,MS],capture_output=True,text=True).stdout.strip()
        out=ref('apply',pos,mv)
        if not out.startswith('position'):
            print('ILLEGAL',e,pos,mv); res='illegal'; break
        pos=out.splitlines()[0].split(':',1)[1].strip()
    # determine winner
    w=None
    if res and 'winner: Pearl' in res: w=0
    if res and 'winner: Ink' in res: w=1
    if w is None: score[A]+=0.5; score[B]+=0.5; r='draw'
    else: score[eng[w]]+=1; r=eng[w]
    print(g, r, (res or '').replace('\n',' | ')[:120], 'FINAL', pos, flush=True)
print(score)
