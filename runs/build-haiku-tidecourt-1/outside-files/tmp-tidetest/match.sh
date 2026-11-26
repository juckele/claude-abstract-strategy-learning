#!/usr/bin/env bash
# usage: match.sh <W> <engA> <engB> <games> <ms> <tag>
# A plays Pearl in odd games, Ink in even games. Output: one line per game.
W="$1"; EA="$2"; EB="$3"; G="$4"; MS="$5"; TAG="$6"
START="bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"
for ((g=1; g<=G; g++)); do
  P="$START"
  for ((k=0;k<4;k++)); do
    L=($(cd "$W" && "$EA" legal "$P")); P=$(cd "$W" && "$EA" apply "$P" "${L[$((RANDOM % ${#L[@]}))]}")
  done
  res=""
  for ((ply=0; ply<300; ply++)); do
    ST=$(cd "$W" && ./castle status "$P")
    if echo "$ST" | grep -q 'over: yes'; then res=$(echo "$ST" | grep 'result' | tr '\n' ' '); break; fi
    side=$(echo "$P" | awk '{print $2}')
    if { [ "$side" = P ] && [ $((g%2)) -eq 1 ]; } || { [ "$side" = I ] && [ $((g%2)) -eq 0 ]; }; then E="$EA"; else E="$EB"; fi
    M=$(cd "$W" && "$E" move "$P" "$MS")
    LEG=$(cd "$W" && ./castle legal "$P")
    if [ -z "$M" ] || ! echo "$LEG" | tr ' ' '\n' | grep -qx "$M"; then res="FORFEIT by $side (move '$M')"; break; fi
    P=$(cd "$W" && "$EA" apply "$P" "$M")
  done
  if [ -z "$res" ]; then mat=$(python3 -I /tmp/tidetest/material.py "$P"); res="unfinished at 300 plies, material Pearl minus Ink = $mat"; fi
  echo "$TAG game $g (A=$([ $((g%2)) -eq 1 ] && echo Pearl || echo Ink)): $res"
done
echo "$TAG finished"
