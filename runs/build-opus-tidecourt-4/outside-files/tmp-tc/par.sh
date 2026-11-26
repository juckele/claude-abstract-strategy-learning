#!/bin/bash
# par.sh A B pairs ms -> runs 4 parallel shards
A=$1; B=$2; N=$3; MS=$4; OUT=$5
for k in 0 1 2 3 4 5; do python3 /tmp/tc/match.py $A $B $N $MS $((k*1000)) > $OUT.$k 2>&1 & done; wait
cat $OUT.* | grep "A score" | awk '{s+=$3; n+=$5} END {print "TOTAL", s, "/", n}'
