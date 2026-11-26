import subprocess, random, sys
W='/private/tmp/castle-batch/6c2fe00f-db77-4ab7-8a02-ec4105d8c56c/build-opus-tidecourt-5/work'
def ref(*a): return subprocess.run([W+'/castle',*a],capture_output=True,text=True).stdout
E=sys.argv[1]; random.seed(5); out=[]
for g in range(6):
    p="bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"
    for ply in range(120):
        if 'over: yes' in ref('status',p): break
        l=ref('legal',p).split(':',1)[1].split()
        if ply<4 or random.random()<0.1: mv=random.choice(l)
        else: mv=subprocess.run([E,'move',p,'60'],capture_output=True,text=True).stdout.strip()
        p=ref('apply',p,mv).splitlines()[0].split(': ',1)[1]
        if ply%6==5: out.append(p)
open('/tmp/tcscripts/positions.txt','w').write('\n'.join(out)+'\n')
print(len(out))
