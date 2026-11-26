import subprocess, sys, urllib.request, urllib.parse
URL = "http://127.0.0.1:29959"

def call(path, data):
    req = urllib.request.Request(URL + path, data=urllib.parse.urlencode(data).encode())
    return urllib.request.urlopen(req).read().decode()

def ref_legal(pos):
    for line in call("/legal", {"position": pos}).splitlines():
        if line.startswith("legal moves:"):
            return line.split(":", 1)[1].split()
    return None

def ref_apply(pos, move):
    for line in call("/apply", {"position": pos, "move": move}).splitlines():
        if line.startswith("position:"):
            return " ".join(line.split(":", 1)[1].split()[:5])
    return "ERR"

out = subprocess.run(["./harness"] + sys.argv[1:], capture_output=True, text=True, check=True).stdout.splitlines()
npos = nmove = bad_legal = mism = 0
pos = None
for i, line in enumerate(out):
    if line.startswith("POS "):
        pos = line[4:]
        npos += 1
        ours = out[i + 1].split()[1:]
        ref = ref_legal(pos)
        if ref is None or sorted(ref) != sorted(ours):
            bad_legal += 1
            if bad_legal <= 10:
                print("LEGAL MISMATCH", pos, "\n  ours:", sorted(ours), "\n  ref: ", ref)
    elif line.startswith("MOVE "):
        nmove += 1
        mv = line[5:]
        nxt = None
        for j in range(i + 1, len(out)):
            if out[j].startswith("POS "):
                nxt = out[j][4:]
                break
            if out[j].startswith("GAME"):
                break
        if nxt is None:
            continue
        res = ref_apply(pos, mv)
        if res != nxt:
            mism += 1
            if mism <= 10:
                print("APPLY MISMATCH", pos, mv, "\n  ours:", nxt, "\n  ref: ", res)
print(f"positions={npos} moves={nmove} legal_mismatch={bad_legal} apply_mismatch={mism}")
