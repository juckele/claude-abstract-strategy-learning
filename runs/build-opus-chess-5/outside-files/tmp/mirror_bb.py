import subprocess,sys
def mirror(fen):
    p=fen.split()
    rows=p[0].split('/')[::-1]
    b='/'.join(r.swapcase() for r in rows)
    side='b' if p[1]=='w' else 'w'
    c=p[2]
    nc=''.join(sorted(c.swapcase(), key=lambda x:'KQkq'.index(x))) if c!='-' else '-'
    ep=p[3] if p[3]=='-' else p[3][0]+str(9-int(p[3][1]))
    return ' '.join([b,side,nc,ep]+p[4:])
for fen in sys.stdin:
    fen=fen.strip()
    if not fen: continue
    a=subprocess.run(['./engine_bbtmp','eval',fen],capture_output=True,text=True).stdout.strip()
    b=subprocess.run(['./engine_bbtmp','eval',mirror(fen)],capture_output=True,text=True).stdout.strip()
    print(a,b,'OK' if a==b else 'MISMATCH',fen)
