#!/usr/bin/env bash
# Plays random games through the referee and compares its legal moves with ./engine legal.
W=/private/tmp/castle-batch/ef310550-97d9-47d7-85f7-5db30e71eede/build-haiku-chess-2/work
GAMES=${1:-30}; MAXPLY=${2:-200}
bad=0; positions=0; ep=0; castles=0
for g in $(seq 1 "$GAMES"); do
  pos="rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"
  for ply in $(seq 1 "$MAXPLY"); do
    ref=$("$W/castle" legal "$pos" | sed -n 's/^legal moves: //p' | tr ' ' '\n' | sort)
    mine=$("$W/engine" legal "$pos" | sort)
    positions=$((positions+1))
    if [ "$ref" != "$mine" ]; then
      bad=$((bad+1)); echo "MISMATCH: $pos"; diff <(echo "$ref") <(echo "$mine") | head -6
      break
    fi
    st=$("$W/castle" status "$pos")
    echo "$st" | grep -q 'over: yes' && break
    [ -z "$ref" ] && break
    # choose a random move, prefer special ones to exercise rules
    spec=$(echo "$ref" | grep -E '^e1g1$|^e1c1$|^e8g8$|^e8c8$' ; true)
    if [ -n "$spec" ] && [ $((RANDOM%3)) -eq 0 ]; then mv=$(echo "$spec" | head -1); castles=$((castles+1))
    else mv=$(echo "$ref" | sort -R | head -1); fi
    # count en passant and promotions
    if [ "${pos#* }" != "" ]; then :; fi
    newpos=$("$W/castle" apply "$pos" "$mv" | sed -n 's/^position: //p')
    if [ -z "$newpos" ]; then echo "APPLY FAILED: $pos $mv"; bad=$((bad+1)); break; fi
    pos=$newpos
  done
done
echo "positions=$positions mismatches=$bad castle-tries=$castles"
