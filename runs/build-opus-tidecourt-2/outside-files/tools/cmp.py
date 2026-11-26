import subprocess, random, sys
def run(*a): return subprocess.run(a, capture_output=True, text=True).stdout
start="bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"
random.seed(int(sys.argv[1]))
bad=0; cnt=0
for g in range(int(sys.argv[2])):
    pos=start
    for ply in range(200):
        ref=run('./castle','legal',pos).split(':',1)[-1].split()
        mine=run('./engine','legal',pos).split()
        cnt+=1
        if sorted(ref)!=sorted(mine):
            bad+=1; print("MISMATCH",pos,set(ref)-set(mine),set(mine)-set(ref))
        if not ref: break
        # prefer captures sometimes to reach endgames
        m=random.choice(ref)
        out=run('./castle','apply',pos,m)
        pos=out.split('\n')[0].split(': ',1)[1]
        st=run('./castle','status',pos)
        if 'over: yes' in st: break
print("checked",cnt,"bad",bad)
