import subprocess, sys
def run(*a): return subprocess.run(a, capture_output=True, text=True).stdout
pos=sys.argv[1]; ms=sys.argv[2]
for ply in range(300):
    st=run('./castle','status',pos)
    if 'over: yes' in st: print(ply, st.replace('\n',' ')); break
    m=run('./engine','move',pos,ms).strip()
    pos=run('./castle','apply',pos,m).split('\n')[0].split(': ',1)[1]
else: print("not over", pos)
