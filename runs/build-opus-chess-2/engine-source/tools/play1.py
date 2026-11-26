import subprocess, sys, urllib.request, urllib.parse
URL="http://127.0.0.1:31588"
def ref(cmd, **kw): return urllib.request.urlopen(URL+"/"+cmd, urllib.parse.urlencode(kw).encode()).read().decode()
fen=sys.argv[1]; eng=sys.argv[2]; ms=sys.argv[3]
for i in range(150):
    st=ref("status",position=fen)
    if "over: yes" in st: print("ply",i,st.replace("\n"," ")); break
    mv=subprocess.run([eng,"move",fen,ms],capture_output=True,text=True).stdout.strip()
    r=ref("apply",position=fen,move=mv); fen=r.split("position:")[1].split("\n")[0].strip()
else: print("not over", fen)
