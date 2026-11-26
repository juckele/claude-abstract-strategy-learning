import subprocess,random,time,sys
E=sys.argv[1]; ms=sys.argv[2]
R='/tmp/tc/ref'
def ref(*a): return subprocess.run([R,*a],capture_output=True,text=True).stdout.strip()
p="bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"
random.seed(int(sys.argv[3])); worst=0
for i in range(120):
    if ref('status',p)!='ongoing': break
    t=time.time(); m=subprocess.run([E,'move',p,ms],capture_output=True,text=True).stdout.strip(); dt=(time.time()-t)*1000
    if dt>worst: worst=dt; print(i,int(dt),p,flush=True)
    if p.split()[1]=='I': m=random.choice([l.split()[0] for l in ref('analyze',p,'1').splitlines()])
    p=ref('apply',p,m)
print('worst',worst)
