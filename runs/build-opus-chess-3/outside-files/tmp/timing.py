import subprocess, time, sys
fens = ["r1bq1rk1/pp2bppp/2n1pn2/3p4/2PP4/2N1PN2/PP3PPP/R1BQKB1R w KQ - 0 8",
"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
"8/5pk1/6p1/3P4/1p3P2/1P4P1/5K2/8 w - - 0 1",
"7Q/8/8/1kp5/6R1/6K1/8/4q3 w - - 23 67",
"r1b1kb1r/3q1ppp/pBp1pn2/8/Np3P2/5B2/PPP3PP/R2Q1RK1 w kq - 0 1",
"2rr3k/pp3pp1/1nnqbN1p/3pN3/2pP4/2P3Q1/PPB4P/R4RK1 w - - 0 1"]
for mode in ["move","analyze"]:
    for f in fens:
        t=time.time(); subprocess.run(["./engine",mode,f,"1000"],capture_output=True); print(mode, "%.0f"%((time.time()-t)*1000))
