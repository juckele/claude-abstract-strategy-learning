#!/bin/sh
# usage: agree.sh engine posfile -> prints 1 if move == analyze first line
E=$1
while IFS= read -r p; do
  a=$($E move "$p" 1000); b=$($E analyze "$p" 1000 | head -1 | cut -d' ' -f1)
  [ "$a" = "$b" ] && echo 1 || echo 0
done < "$2"
