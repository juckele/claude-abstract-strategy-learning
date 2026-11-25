#!/bin/zsh
# usage: bigtest.sh label "ENV=.. ENV2=.." [args]
label=$1; envs=$2; shift 2
for k in 1 2 3 4 5 6 7 8 9; do (env ${=envs} SEED=$k ./engine selfplay 22 ${MS:-50} "$@" | tail -1) & done | awk -v l="$label" '{w+=$3; split($3,a,"/"); n+=a[2]; m+=$5} END {print l": games", n, "p1 wins", w, "avg margin", m/9}'
