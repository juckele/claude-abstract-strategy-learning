import sys
w=[float(x) for x in open(sys.argv[1]).read().split()]
o=["/* fitted troop weights (centipoints) */","static const int WT[10][5] = {{0,0,0,0,0},"]
for r in range(9): o.append("  {0,"+",".join(str(round(100*w[r*4+t])) for t in range(4))+"},")
o.append("};")
o.append("static const int WG[5] = {0,"+",".join(str(round(100*w[36+t])) for t in range(4))+"};")
o.append("static const int WB[5] = {0,"+",".join(str(round(100*w[40+t])) for t in range(4))+"};")
o.append("#define WTEMPO %d"%round(100*w[44]))
open(sys.argv[2],'w').write("\n".join(o)+"\n")
