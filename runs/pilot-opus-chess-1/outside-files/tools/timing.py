import subprocess, random, time, sys
C='./castle'
def legal(f):
    o=subprocess.run([C,'legal',f],capture_output=True,text=True).stdout
    return o.split(':',1)[1].split() if ':' in o else []
def apply(f,m):
    for l in subprocess.run([C,'apply',f,m],capture_output=True,text=True).stdout.splitlines():
        if l.startswith('position:'): return l.split(':',1)[1].strip()
random.seed(int(sys.argv[1]))
worst=[]
for g in range(3):
    f='rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1'
    for ply in range(150):
        ms=legal(f)
        if not ms: break
        if ply%2==0:
            t=time.time(); m=subprocess.run(['./engine','move',f,'1000'],capture_output=True,text=True).stdout.strip(); dt=(time.time()-t)*1000
            worst.append((dt,f))
        else: m=random.choice(ms)
        f=apply(f,m)
worst.sort(reverse=True)
for w in worst[:5]: print(round(w[0]), w[1])
