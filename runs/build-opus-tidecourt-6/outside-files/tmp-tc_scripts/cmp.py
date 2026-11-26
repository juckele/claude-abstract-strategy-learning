import subprocess, random, sys
W=sys.argv[1]
def ref(*a): return subprocess.run([W+'/castle',*a],capture_output=True,text=True).stdout.strip()
random.seed(int(sys.argv[2]))
bad=0
for g in range(int(sys.argv[3])):
    pos="bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"
    for ply in range(200):
        r=ref('legal',pos)
        rl=set(r.split(':',1)[1].split()) if ':' in r else set()
        el=set(subprocess.run([W+'/engine','legal',pos,'1'],capture_output=True,text=True).stdout.split())
        if rl!=el:
            print("MISMATCH",pos,"ref-only",rl-el,"eng-only",el-rl); bad+=1; break
        if not rl: break
        mv=random.choice(sorted(rl))
        pos=ref('apply',pos,mv).splitlines()[0].split(':',1)[1].strip()
print("done bad",bad, "lastpos",pos)
