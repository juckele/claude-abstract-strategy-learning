#!/bin/bash
# usage: pm.sh A B gamesPerProc ms procs
cd /private/tmp/castle-batch/dff5b88e-c3c0-44e6-9227-488205dca7f7/build-opus-tidecourt-6/work
for i in $(seq 1 $5); do python3 -I /tmp/tc_scripts/match.py $1 $2 $3 $4 $((i*101)) > /tmp/tc_scripts/out_$i.txt 2>&1 & done
wait
cat /tmp/tc_scripts/out_*.txt | grep -c draw
python3 - "$1" "$2" <<'P'
import glob,ast,sys
t={}
for f in glob.glob('/tmp/tc_scripts/out_*.txt'):
    l=open(f).read().strip().splitlines()[-1]
    d=ast.literal_eval(l)
    for k,v in d.items(): t[k]=t.get(k,0)+v
print(t)
P
cat /tmp/tc_scripts/out_*.txt > /tmp/tc_scripts/last_games.txt; rm -f /tmp/tc_scripts/out_*.txt
