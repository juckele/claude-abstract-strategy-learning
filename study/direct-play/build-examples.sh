#!/usr/bin/env bash
# Writes example messages to examples/, so the wording of every arm can be read without running anything.
#   study/direct-play/build-examples.sh
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"; cd "$here"
p() { node prompt.mjs "$@"; }
start="ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B"
after="ddddddddd/ddddddddd/........./....C..../........./........./........./DDDD.DDDD/DDDDDDDDD R"
mid="ddddBw.Bw/wBd..d.../........./..CCw..C./...C.C.../b...c.c../........./...BW.D.D/b.D...DDD R"
mkdir -p examples
for view in position move; do
  p marches $view nolist first "$start"         > examples/marches-$view-first-message.md
  p marches $view nolist first "$after" e2-e6   > examples/marches-$view-first-message-moving-second.md
  p marches $view nolist turn "$mid" d4-d2      > examples/marches-$view-later-message.md
  p marches $view nolist illegal "$mid" a1-a4   > examples/marches-$view-illegal-message.md
  p marches $view list first "$start"           > examples/marches-$view-list-first-message.md
  p marches $view list turn "$mid" d4-d2        > examples/marches-$view-list-later-message.md
done
p marches position nolist illegal "$mid"        > examples/marches-position-no-move-line-message.md
p tidecourt position nolist first "bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0" > examples/tidecourt-position-first-message.md
p chess move nolist first "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1" e2e4 > examples/chess-move-first-message-moving-second.md
wc -w examples/*
