#!/usr/bin/env bash
# Runs engine builds for one game one after another, so two builds of the same game are never running at once.
# Before each build it checks what has been spent and stops the chain at the limit.
#
#   study/build-chain.sh <game> <stop-at-usd> <model>:<n> [<model>:<n> ...]
#   e.g. study/build-chain.sh marches 170 opus:2 opus:3 sonnet:1
#
# Each build is filed as build-<model>-<game>-<n> with the $10 cap the task text names.
#
# Each build works under its own folder with a random name inside $CASTLE_BATCH (default /tmp/castle-batch),
# which is made unlistable. A session that climbs out of its folder finds nothing but itself there and can't
# list the folder above to find another build's work.
set -uo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
game="$1"; limit="$2"; shift 2
base="${CASTLE_BATCH:-/tmp/castle-batch}"
mkdir -p "$base" && chmod 300 "$base"
for item in "$@"; do
  model="${item%%:*}"; n="${item##*:}"
  if ! node "$here/spent.mjs" --below "$limit"; then echo "=== stopped before $item: spending has reached \$$limit"; exit 0; fi
  CASTLE_RUNS="$base/$(uuidgen | tr 'A-Z' 'a-z')" node "$here/run-build.mjs" --game "$game" --model "$model" --id "build-$model-$game-$n" --budget 10
  echo "=== finished $game $item (exit $?)"
done
