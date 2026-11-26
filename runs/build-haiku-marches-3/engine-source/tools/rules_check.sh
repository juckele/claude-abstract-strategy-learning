#!/usr/bin/env bash
# Compares the engine's move generator and move application with the referee on random games.
# usage: rules_check.sh <games> <step binary> <work dir>
games=$1; step=$2; work=$3
start="ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B"
fails=0; plies=0
for g in $(seq 1 "$games"); do
  pos=$start
  for i in $(seq 1 300); do
    st=$("$step" "$pos" -)
    case "$st" in OVER*) break;; esac
    mine=$(printf '%s\n' "$st" | sed -n 's/^L //p' | sort)
    ref=$("$work/castle" legal "$pos" | sed -n 's/^legal moves: //p' | tr ' ' '\n' | sed '/^$/d' | sort)
    if [ "$mine" != "$ref" ]; then echo "LEGAL MISMATCH at $pos"; diff <(echo "$mine") <(echo "$ref") | head; fails=$((fails+1)); break; fi
    m=$(printf '%s\n' "$mine" | shuf -n1)
    [ -z "$m" ] && { echo "NO MOVES at $pos"; fails=$((fails+1)); break; }
    refpos=$("$work/castle" apply "$pos" "$m" | sed -n 's/^position: //p')
    mypos=$("$step" "$pos" "$m" | sed -n 's/^R //p')
    if [ "$refpos" != "$mypos" ]; then echo "APPLY MISMATCH $pos $m"; echo "ref $refpos"; echo "me  $mypos"; fails=$((fails+1)); break; fi
    pos=$mypos; plies=$((plies+1))
  done
done
echo "games=$games plies=$plies fails=$fails"
