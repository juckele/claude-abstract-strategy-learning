import subprocess, sys
sys.argv=[sys.argv[0]]
exec(open("tools/match.py").read().split("res = []")[0].replace("A, B, N, MS = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]","A=B='tools/e1';MS='300'"))
pos = START; n=0
while True:
    st = status(pos)
    if st.get("over")=="yes": break
    m = subprocess.run([A,"move",pos,MS],capture_output=True,text=True).stdout.strip()
    pos = apply(pos,m); n+=1
    if n%20==0 or n<12: print(n,m); print(castle("board",pos))
print(st)
print(castle("board",pos))
