import subprocess, sys, random, urllib.request, urllib.parse
from concurrent.futures import ThreadPoolExecutor
URL="http://127.0.0.1:27792"
def ref(cmd, **kw):
    d=urllib.parse.urlencode(kw).encode()
    return urllib.request.urlopen(URL+"/"+cmd, d).read().decode()
def apply(fen, m):
    out=ref("apply", position=fen, move=m)
    for l in out.splitlines():
        if l.startswith("position:"): return l.split(":",1)[1].strip()
    return None
def legal(fen):
    out=ref("legal", position=fen)
    return out.split(":",1)[1].split()
START="rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"
def opening(seed):
    r=random.Random(seed); f=START
    for i in range(6):
        f=apply(f, r.choice(legal(f)))
    return f
def play(a, b, fen, ms):
    # returns score for a (1, .5, 0)
    eng=[a,b]; turn=0; seen={}
    for ply in range(400):
        key=" ".join(fen.split()[:4]); seen[key]=seen.get(key,0)+1
        if seen[key]>=3: return 0.5
        st=ref("status", position=fen)
        if "over: yes" in st:
            if "winner: White" in st: w=0
            elif "winner: Black" in st: w=1
            else: return 0.5
            white_is_a = (turn%2==0) == (fen.split()[1]=='w') if False else None
            return 1.0 if winner_is(w)==0 else 0.0
        if int(fen.split()[4])>=100: return 0.5
        side = 0 if fen.split()[1]=='w' else 1
        e = eng[(side + offset[0]) % 2]
        try:
            mv=subprocess.run([e,"move",fen,str(ms)],capture_output=True,text=True,timeout=2*ms/1000+0.5).stdout.strip()
        except subprocess.TimeoutExpired:
            mv=""
        n=apply(fen, mv) if mv else None
        if not n or mv not in legal(fen):
            print("ILLEGAL/timeout by", e, fen, mv, flush=True)
            return 0.0 if e==a else 1.0
        fen=n
    return 0.5
def game(args):
    a,b,fen,ms,a_white=args
    side0 = fen.split()[1]
    # engine index for white
    def run():
        eng_w, eng_b = (a,b) if a_white else (b,a)
        seen={}; f=fen
        for ply in range(400):
            key=" ".join(f.split()[:4]); seen[key]=seen.get(key,0)+1
            if seen[key]>=3: return 0.5
            st=ref("status", position=f)
            if "over: yes" in st:
                if "winner: White" in st: return 1.0 if a_white else 0.0
                if "winner: Black" in st: return 0.0 if a_white else 1.0
                return 0.5
            e = eng_w if f.split()[1]=='w' else eng_b
            try:
                mv=subprocess.run([e,"move",f,str(ms)],capture_output=True,text=True,timeout=2*ms/1000+0.5).stdout.strip()
            except subprocess.TimeoutExpired:
                mv=""
            if mv not in legal(f):
                print("ILLEGAL/timeout by", e, f, mv, flush=True)
                return 0.0 if e==a else 1.0
            f=apply(f, mv)
        return 0.5
    return run()
if __name__=="__main__":
    a,b,n,ms=sys.argv[1],sys.argv[2],int(sys.argv[3]),int(sys.argv[4])
    par=int(sys.argv[5]) if len(sys.argv)>5 else 4
    ops=[opening((int(sys.argv[6]) if len(sys.argv)>6 else 1000)+i) for i in range(n)]
    jobs=[]
    for o in ops:
        jobs.append((a,b,o,ms,True)); jobs.append((a,b,o,ms,False))
    with ThreadPoolExecutor(par) as ex:
        res=list(ex.map(game, jobs))
    s=sum(res); print(f"{a} vs {b}: {s}/{len(res)}  ({res.count(1.0)}W {res.count(0.5)}D {res.count(0.0)}L)")
