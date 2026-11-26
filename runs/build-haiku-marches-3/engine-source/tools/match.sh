#!/usr/bin/env bash
# Self-play match between two engine binaries; the engine's own rules code (step) does the play.
# usage: match.sh <engineA> <engineB> <games> <msA> <msB> <step binary> <outfile>
# Colours alternate; each game starts from a random 8-ply opening. One output line per game.
A=$1; B=$2; games=$3; msA=$4; msB=$5; step=$6; out=$7
start="ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B"
: > "$out"
for g in $(seq 1 "$games"); do
  pos=$start
  if [ $((g % 2)) -eq 1 ]; then blueis=A; else blueis=B; fi
  if [ "$blueis" = A ]; then blue=$A; red=$B; tmB=$msA; tmR=$msB; else blue=$B; red=$A; tmB=$msB; tmR=$msA; fi
  forfeit=""
  for k in $(seq 1 8); do
    m=$("$step" "$pos" - | sed -n 's/^L //p' | shuf -n1)
    pos=$("$step" "$pos" "$m" | sed -n 's/^R //p')
  done
  for i in $(seq 1 400); do
    st=$("$step" "$pos" -)
    case "$st" in OVER*) break;; esac
    side=$(printf '%s' "$pos" | awk '{print $2}')
    if [ "$side" = "B" ]; then eng=$blue; t=$tmB; else eng=$red; t=$tmR; fi
    mv=$("$eng" move "$pos" "$t" | head -1)
    if [ -z "$mv" ]; then forfeit="$side"; break; fi
    nxt=$("$step" "$pos" "$mv" | sed -n 's/^R //p')
    if [ -z "$nxt" ]; then forfeit="$side"; break; fi
    pos=$nxt
  done
  if [ -n "$forfeit" ]; then
    # the side that could not move loses
    if [ "$forfeit" = "B" ]; then loser=$blueis; else loser=$([ "$blueis" = A ] && echo B || echo A); fi
    winner=$([ "$loser" = A ] && echo B || echo A)
    echo "$g forfeit $forfeit winner $winner diff NA" >> "$out"
    continue
  fi
  res=$(printf '%s\n' "$st" | awk '{print $2}')
  # Blue wins only with a positive difference: a tie goes to Red
  if [ "$res" -gt 0 ]; then bw=B; else bw=R; fi
  if [ "$bw" = B ]; then winner=$blueis; else winner=$([ "$blueis" = A ] && echo B || echo A); fi
  echo "$g winner $winner diff $res" >> "$out"
done
