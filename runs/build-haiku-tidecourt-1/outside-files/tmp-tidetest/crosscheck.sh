#!/usr/bin/env bash
# usage: crosscheck.sh <work dir> <games> <start position>
W="$1"; G="$2"; START="$3"
fails=0; plies=0; overs=0; shelters=0
for ((g=0; g<G; g++)); do
  P="$START"
  for ((k=0; k<400; k++)); do
    R=$(cd "$W" && ./castle legal "$P" | sed 's/^legal moves: //' | tr ' ' '\n' | sort | tr '\n' ' ')
    E=$(cd "$W" && ./engine legal "$P" | tr ' ' '\n' | sort | tr '\n' ' ')
    if [ "$R" != "$E" ]; then echo "LEGAL MISMATCH game $g ply $k: $P"; echo " ref: $R"; echo " eng: $E"; fails=$((fails+1)); break; fi
    plies=$((plies+1))
    RS=$(cd "$W" && ./castle status "$P")
    ES=$(cd "$W" && ./engine status "$P")
    RO=0; echo "$RS" | grep -q 'over: yes' && RO=1
    EO=0; echo "$ES" | grep -q '^over' && EO=1
    if [ "$RO" != "$EO" ]; then echo "STATUS MISMATCH game $g ply $k: $P"; echo " ref: $RS"; echo " eng: $ES"; fails=$((fails+1)); break; fi
    if [ "$RO" = 1 ]; then overs=$((overs+1)); break; fi
    arr=($R)
    if [ ${#arr[@]} -eq 0 ]; then break; fi
    M=${arr[$((RANDOM % ${#arr[@]}))]}
    case "$M" in *=*|*-*) ;; esac
    RA=$(cd "$W" && ./castle apply "$P" "$M" | sed -n 's/^position: \(.*\)$/\1/p' | awk '{print $1,$2,$3,$4,$5}')
    EA=$(cd "$W" && ./engine apply "$P" "$M")
    if [ "$RA" != "$EA" ]; then echo "APPLY MISMATCH game $g ply $k move $M"; echo " ref: $RA"; echo " eng: $EA"; fails=$((fails+1)); break; fi
    if [ "${M:2:1}" = "-" ] && [ "${M:0:1}" != "${M:3:1}" ] && [ "${M:1:1}" = "${M:4:1}" ]; then shelters=$((shelters+1)); fi
    P="$EA"
  done
done
echo "done: start=[$START] games=$G plies=$plies overs=$overs mismatches=$fails"
