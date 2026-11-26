import subprocess, random, sys
# usage: match.py engA engB pairs ms seed
def run(*a): return subprocess.run(a, capture_output=True, text=True).stdout
C='./castle'
start="bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"
A,B,pairs,ms,seed=sys.argv[1],sys.argv[2],int(sys.argv[3]),sys.argv[4],int(sys.argv[5])
random.seed(seed)
def play(pos, white, black):
    for ply in range(400):
        st=run(C,'status',pos)
        if 'over: yes' in st:
            if 'Pearl' in st.split('over: yes',1)[1] and 'win' in st: pass
            return st
        eng = white if ' P ' in pos else black
        m=run(eng,'move',pos,ms).strip()
        out=run(C,'apply',pos,m)
        if not out.startswith('position'): return 'ILLEGAL by '+eng+' '+m+' '+pos
        pos=out.split('\n')[0].split(': ',1)[1]
    return 'over: yes draw (ply cap)'
score=0.0; n=0
for i in range(pairs):
    pos=start
    for k in range(6):
        mv=run(C,'legal',pos).split(':',1)[1].split()
        pos=run(C,'apply',pos,random.choice(mv)).split('\n')[0].split(': ',1)[1]
    for white,black in ((A,B),(B,A)):
        st=play(pos,white,black)
        res=st.replace('\n',' | ')
        # determine winner
        w = 'Pearl' if 'winner: Pearl' in st or 'Pearl wins' in st else ('Ink' if 'winner: Ink' in st or 'Ink wins' in st else None)
        if w is None: s=0.5
        else: s = 1.0 if (w=='Pearl')==(white==A) else 0.0
        score+=s; n+=1
        print(f"game {n}: A={'P' if white==A else 'I'} score {s} :: {res}", flush=True)
print(f"A score {score}/{n}")
