#!/usr/bin/env bash
# Novelty test. Each run gives one model the rules of one game and asks whether the game already exists.
# Marches is the game under test. The four controls are well-known games described under invented themes; a
# test that works should recognise them.
#
# Two conditions per game: "memory" (no tools) and "web" (web search and fetch only). Each run is a headless
# Claude Code session in its own empty folder, in safe mode, so it sees no project files or instructions.
#
#   novelty/run.sh [model]            # all games, both conditions
#   novelty/run.sh opus marches web   # one run
#
# Results: novelty/results/<game>.<condition>.<model>.json (the CLI's JSON, with the answer and the cost).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
model="${1:-opus}"
games=(${2:-marches control-chess control-xiangqi control-go control-blokus-duo})
conds=(${3:-memory web})
work="$(mktemp -d)"
mkdir -p "$here/results"

rules() {
  if [ "$1" = marches ]; then sed '/^## Notation/,$d' "$here/../game/rules.md"; else cat "$here/descriptions/$1.md"; fi
}
method() {
  if [ "$1" = web ]; then echo "Search the web as much as you need to, and check what you find against the rules."
  else echo "You have no tools for this. Answer from what you know."; fi
}
run() {
  local game="$1" cond="$2" dir="$work/$1.$2" out="$here/results/$1.$2.$model.json"
  local prompt="$work/$1.$2.prompt.txt"
  # A result is a record of one run. Never overwrite one: move or delete it first to run that cell again.
  if [ -e "$out" ]; then echo "skipped $game $cond: $out exists" >&2; return; fi
  mkdir -p "$dir"
  METHOD="$(method "$cond")" RULES="$(rules "$game")" python3 - "$here/prompt.md" > "$prompt" <<'PY'
import os, sys
t = open(sys.argv[1]).read()
sys.stdout.write(t.replace('{{METHOD}}', os.environ['METHOD']).replace('{{RULES}}', os.environ['RULES']))
PY
  local tools=() budget=1
  if [ "$cond" = web ]; then tools=(--tools "WebSearch,WebFetch" --allowedTools "WebSearch WebFetch"); budget=6
  else tools=(--tools ""); fi
  # The prompt goes in on stdin and the folder stays empty, so there is nothing for the run to read. The user's
  # own settings and the launching shell's environment are left out, so the run is the same whoever starts it.
  # (The runs of 2026-11-24 were made before this: their sessions were told the path of one extra working
  # folder from the user's settings. They had no tool that could read it.)
  (cd "$dir" && env -i HOME="$HOME" USER="$USER" PATH="$PATH" TMPDIR="${TMPDIR:-/tmp}" LANG=en_US.UTF-8 TERM=dumb \
      claude -p --safe-mode --setting-sources project --model "$model" "${tools[@]}" --output-format json \
      --max-budget-usd "$budget" < "$prompt" > "$out" 2> "$work/$game.$cond.stderr.txt") || echo "FAILED $game $cond" >&2
  echo "done $game $cond"
}
for g in "${games[@]}"; do for c in "${conds[@]}"; do run "$g" "$c" & done; done
wait
