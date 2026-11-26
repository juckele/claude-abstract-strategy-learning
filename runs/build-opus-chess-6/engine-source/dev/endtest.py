import sys, subprocess
sys.path.insert(0,'.')
from match import apply, ref
fen=sys.argv[1]; ms=sys.argv[2]
for ply in range(200):
    st=ref("status",position=fen)
    if "over: yes" in st: print("over at ply",ply,st.replace("\n"," ")); break
    mv=subprocess.run(["./dev","move",fen,ms],capture_output=True,text=True).stdout.strip()
    fen=apply(fen,mv)
else: print("not over", fen)
