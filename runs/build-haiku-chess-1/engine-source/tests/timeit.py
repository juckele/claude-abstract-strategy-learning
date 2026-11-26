import subprocess, sys, time
ENGINE = sys.argv[1]
cases = [
 ("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 1),
 ("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 50),
 ("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 200),
 ("Q6k/8/6QK/8/8/8/8/8 w - - 0 1", 200),
 ("qqqqkqqq/8/8/8/8/8/8/QQQQKQQQ w - - 0 1", 200),
 ("r3k2r/pppq1ppp/2n2n2/3pp3/3PP3/2N2N2/PPPQ1PPP/R3K2R w KQkq - 0 1", 200),
]
for fen, ms in cases:
    t = time.time()
    subprocess.run([ENGINE, 'move', fen, str(ms)], capture_output=True)
    print(f"{ms:5d} ms  took {1000*(time.time()-t):7.1f} ms  {fen}")
