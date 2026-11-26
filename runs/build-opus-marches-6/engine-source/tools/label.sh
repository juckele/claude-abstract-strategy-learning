#!/bin/sh
# label each position in file $1 with the engine's best analyze score
while IFS= read -r p; do
  s=$(./eng_t9 analyze "$p" 200 | head -1 | cut -d' ' -f2)
  echo "$p|$s"
done < "$1"
