import subprocess, random, sys
W=sys.argv[1]
def run(*a): return subprocess.run(a,capture_output=True,text=True,cwd=W).stdout
start="ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B"
random.seed(int(sys.argv[2]))
for g in range(int(sys.argv[3])):
    pos=start; n=0
    while True:
        st=run('./castle','status',pos)
        mine=sorted(run('./engine','legal',pos).split())
        ref=sorted(run('./castle','legal',pos).replace('legal moves:','').split())
        if mine!=ref and not ('over: yes' in st):
            print("MISMATCH",pos,set(mine)^set(ref)); break
        if not ref or 'over: yes' in st: print("end",n,st.strip()); break
        m=random.choice(ref); pos=run('./castle','apply',pos,m).split('\n')[0].replace('position: ','').strip(); n+=1
