#!/usr/bin/env bash
# Cross-check ./engine against the referee on random games.
# usage: tools/rulecheck.sh [games] [max_plies] [seed]   (run from the work folder)
games=${1:-5}
maxp=${2:-200}
seed=${3:-$RANDOM}
start="bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"
bad=0
checked=0
for g in $(seq "$games"); do
  pos="$start"
  for ply in $(seq "$maxp"); do
    ref=$(./castle legal "$pos" | sed 's/^legal moves: //' | tr ' ' '\n' | grep -v '^$' | sort)
    ours=$(./engine analyze "$pos" 5 | cut -d' ' -f1 | sort)
    checked=$((checked+1))
    if [ "$ref" != "$ours" ]; then
      echo "LEGAL MISMATCH game $g ply $ply: $pos"
      echo "  ref-only:  $(comm -23 <(echo "$ref") <(echo "$ours") | tr '\n' ' ')"
      echo "  ours-only: $(comm -13 <(echo "$ref") <(echo "$ours") | tr '\n' ' ')"
      bad=$((bad+1)); break
    fi
    st_ref=$(./castle status "$pos" | grep -v '^$')
    st_ours=$(./engine status "$pos")
    if [ "$st_ref" != "$st_ours" ]; then
      echo "STATUS MISMATCH game $g ply $ply: $pos"
      echo "  ref: $(echo $st_ref)"; echo "  ours: $(echo $st_ours)"
      bad=$((bad+1)); break
    fi
    [ -z "$ref" ] && break
    mv=$(echo "$ref" | awk -v s="$seed$g$ply" 'BEGIN{srand(s)} {a[NR]=$0} END{print a[int(rand()*NR)+1]}')
    out=$(./castle apply "$pos" "$mv")
    pos=$(echo "$out" | sed -n 's/^position: //p')
    if [ -z "$pos" ]; then echo "APPLY FAILED: $out"; bad=$((bad+1)); break; fi
  done
done
echo "positions checked: $checked, mismatches: $bad, seed $seed"
