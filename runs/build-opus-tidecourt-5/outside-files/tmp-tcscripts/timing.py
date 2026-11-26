import subprocess, time, sys
E=sys.argv[1]
P=[l.strip() for l in open('/tmp/tcscripts/positions.txt') if l.strip()]
res=[]
for p in P[::2]:
    for mode in ('move','analyze'):
        t=time.time(); out=subprocess.run([E,mode,p,'1000'],capture_output=True,text=True,env={'TCDEBUG':'1'}); dt=time.time()-t
        res.append((dt,mode,p,out.stderr.strip().replace('\n',' | ')))
res.sort(reverse=True)
for r in res[:5]: print("%.3f"%r[0], r[1], r[3], r[2])
