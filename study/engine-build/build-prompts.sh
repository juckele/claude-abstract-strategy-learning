#!/usr/bin/env bash
# Assembles the three engine-build prompts from one shared task (task.md) and each game's own text. The
# prompts differ only in the game section and in the unit of the analysis score.
#   study/engine-build/build-prompts.sh [budget-usd]
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"; root="$here/../.."
budget="${1:-10}"
build() {   # name, score unit, files that make up the game section
  local name="$1" unit="$2"; shift 2
  GAME="$(for f in "$@"; do cat "$f"; echo; done)" UNIT="$unit" BUDGET="$budget" python3 - "$here/task.md" > "$here/prompts/$name.md" <<'PY'
import os, sys
t = open(sys.argv[1]).read()
for k in ('GAME', 'BUDGET'): t = t.replace('{{' + k + '}}', os.environ[k].rstrip('\n') if k == 'GAME' else os.environ[k])
sys.stdout.write(t.replace('{{SCORE_UNIT}}', os.environ['UNIT']))
PY
}
build chess     "in centipawns (100 is one pawn)" "$root/game/chess.md" "$here/draws-chess.md"
build tidecourt "in hundredths of a Minnow (100 is one Minnow)" "$root/novelty/descriptions/control-chess.md" "$root/game/tidecourt-notation.md" "$here/draws-tidecourt.md"
build marches   "in points: your estimate of the final score difference, the total of the player who made the move minus the other player's total" "$root/game/rules.md"
wc -w "$here"/prompts/*.md
