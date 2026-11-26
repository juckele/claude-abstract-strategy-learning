#!/bin/zsh
cd /private/tmp/castle-batch/19925f39-84cf-4063-bc6f-4482af9f8e5c/build-sonnet-tidecourt-1/work
bad=0
for g in $(seq 1 $1); do
 pos="bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0"
 for i in $(seq 1 120); do
  a=$(./castle legal "$pos" | sed 's/legal moves: //' | tr ' ' '\n' | sort | grep -v '^$')
  b=$(./engine legal "$pos" | sort)
  if [ "$a" != "$b" ]; then echo "MISMATCH $pos"; diff <(echo "$a") <(echo "$b"); bad=1; break; fi
  [ -z "$a" ] && break
  mv=$(echo "$a" | awk 'BEGIN{srand()}{l[NR]=$0}END{print l[int(rand()*NR)+1]}')
  out=$(./castle apply "$pos" "$mv"); pos=$(echo "$out" | grep "^position:" | sed "s/^position: *//")
 done
done
echo done bad=$bad
