#!/usr/bin/env bash
# random positions from random play; check move == first line of analyze
W="$1"; N="$2"; MS="$3"
ok=0; bad=0
P="bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"
for ((i=0;i<N;i++)); do
  # random walk of 12 plies
  for ((k=0;k<12;k++)); do
    L=($(cd "$W" && ./engine legal "$P"))
    [ ${#L[@]} -eq 0 ] && break
    P=$(cd "$W" && ./engine apply "$P" "${L[$((RANDOM % ${#L[@]}))]}")
  done
  M=$(cd "$W" && ./engine move "$P" "$MS")
  F=$(cd "$W" && ./engine analyze "$P" "$MS" | head -1 | cut -d' ' -f1)
  if [ "$M" == "$F" ]; then ok=$((ok+1)); else bad=$((bad+1)); echo "DIFF [$P] move=$M first=$F"; fi
  L2=$(cd "$W" && ./engine legal "$P" | wc -w)
  A=$(cd "$W" && ./engine analyze "$P" 100 | wc -l)
  [ "$A" -ne "$L2" ] && echo "COUNT MISMATCH $P"
done
echo "consistent=$ok inconsistent=$bad"
