import subprocess, random, sys
W=sys.argv[1]
def ref(*a): return subprocess.run([W+'/castle',*a],capture_output=True,text=True).stdout.strip()
def eng(p): return sorted(subprocess.run([sys.argv[4],'legal',p,'1'],capture_output=True,text=True).stdout.split())
random.seed(int(sys.argv[2]))
bad=0; cnt=0
for g in range(int(sys.argv[3])):
    p="bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"
    for ply in range(150):
        r=ref('legal',p)
        rl=sorted(r.split(':',1)[1].split()) if ':' in r else []
        el=eng(p); cnt+=1
        if rl!=el:
            bad+=1; print("MISMATCH",p,"ref-only",set(rl)-set(el),"eng-only",set(el)-set(rl)); break
        if not rl: break
        # prefer captures/promotions sometimes to reach endgames
        out=ref('apply',p,random.choice(rl))
        p=out.splitlines()[0].split(': ',1)[1]
        if 'over: yes' in ref('status',p): break
print("positions",cnt,"bad",bad, "last", p)
