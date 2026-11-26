import subprocess, sys, random, concurrent.futures as cf
W = "/private/tmp/castle-batch/3fdb10f2-2bf0-4426-819a-577b86ed9984/build-opus-marches-6/work/"
START = "ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B"
def castle(*a):
    return subprocess.run([W+"castle", *a], capture_output=True, text=True).stdout
def legal(p):
    o = castle("legal", p).strip()
    return o.split(":",1)[1].split()
def apply(p, m):
    for l in castle("apply", p, m).splitlines():
        if l.startswith("position:"): return l.split(":",1)[1].strip()
    raise Exception("bad apply "+p+" "+m)
def status(p):
    d = {}
    for l in castle("status", p).splitlines():
        if ":" in l: k,v = l.split(":",1); d[k.strip()] = v.strip()
    return d
def play(args):
    eb, er, ms, seed = args
    rnd = random.Random(seed); p = START
    for i in range(2):
        p = apply(p, rnd.choice(legal(p)))
    while True:
        st = status(p)
        if st.get("over") == "yes": return st
        side = p.split()[1]
        cmd = (eb if side == "B" else er)
        o = subprocess.run(cmd.split() + ["move", p, str(ms)], capture_output=True, text=True).stdout.strip()
        if o not in legal(p): return {"illegal": side, "move": o, "pos": p}
        p = apply(p, o)
def main():
    a, b, n, ms = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
    jobs = []
    for g in range(n):
        jobs.append((a, b, ms, g, "A"))  # A blue
        jobs.append((b, a, ms, g, "B"))
    sa = 0; diff = 0
    with cf.ThreadPoolExecutor(int(sys.argv[5]) if len(sys.argv) > 5 else 4) as ex:
        res = list(ex.map(lambda j: (j, play(j[:4])), jobs))
    for j, st in res:
        if "illegal" in st: print("ILLEGAL", st); continue
        sc = st["score"]  # "Blue x, Red y"
        bl = int(sc.split(",")[0].split()[1]); rd = int(sc.split(",")[1].split()[1])
        d = bl - rd if j[4] == "A" else rd - bl
        win = (bl > rd) == (j[4] == "A")
        sa += win; diff += d
    print(f"A wins {sa}/{len(res)}  avg margin for A {diff/len(res):.2f}")
main()
