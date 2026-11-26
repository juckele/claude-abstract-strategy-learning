#!/usr/bin/env bash
# compare legal move sets of ./engine and the referee for one position; also status
pos="$1"
ref=$(./castle legal "$pos" | sed 's/^legal moves: //' | tr ' ' '\n' | grep -v '^$' | sort)
ours=$(./engine analyze "$pos" 5 | cut -d' ' -f1 | sort)
if [ "$ref" == "$ours" ]; then echo "same $(echo "$ref" | wc -l | tr -d ' ') moves"; else
echo "DIFF ref-only: $(comm -23 <(echo "$ref") <(echo "$ours") | tr '\n' ' ') | ours-only: $(comm -13 <(echo "$ref") <(echo "$ours") | tr '\n' ' ')"; fi
[ "$(./castle status "$pos")" == "$(./engine status "$pos")" ] && echo "status same" || { echo "status ref:"; ./castle status "$pos"; echo "status ours:"; ./engine status "$pos"; }
