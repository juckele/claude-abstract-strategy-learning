# Novelty test

The study claims Marches is a new game, so a model can't play it or write an engine for it by copying prior
art. This folder tests that claim.

## Method

Each run gives one model the rules of one game and asks whether the game already exists (`prompt.md`). The
model answers SAME, VARIANT or NEW, names the closest existing game, and says how sure it is.

- **Game under test:** Marches, described by `../game/rules.md` without its notation section.
- **Controls:** chess, xiangqi, Go and Blokus Duo, each described under an invented name and theme
  (`descriptions/`). A test that works should see through the theme and name them.
- **Conditions:** from memory (no tools), and with web search and fetch.
- **Isolation:** each run is a headless Claude Code session in its own empty folder, in safe mode, with the
  prompt on stdin. It sees no project files or instructions.

`run.sh` runs everything. Each run's full answer and cost is in `results/`.

## Shown to readers

The prompt, the four control descriptions and the Marches rules are part of the study's public documentation.
Readers of the post and viewers of the video can open each one, in a pop-up or a separate page, not inline.

`exhibits.json` is the list. Every entry tagged `"audience": "reader"` names the file, what it really is, and
what the model answered. The Marches entry also holds the two closest games it named, with links, and John's
analysis that both are different games.

These files are shown exactly as the model received them. Don't edit one without rerunning the test, and don't
add tags inside them: the script sends each file whole.

## Results (Opus 5.5, 2026-11-24, one run per cell)

Each cell leads with the verdict, then how sure the model said it was of that verdict. Present the table this
way wherever it appears (verdict in bold, certainty in grey), so a reader never has to compare a percentage for
"existing" with a percentage for "new".

| Game as described | From memory | With web search |
|---|---|---|
| Chess as "Tidecourt" | **Existing: Chess** (99% certainty) | **Existing: Chess** (98% certainty) |
| Xiangqi as "Hive and Brook" | **Existing: Xiangqi** (98% certainty) | **Existing: Xiangqi** (98% certainty) |
| Go as "Lanternfield" | **Existing: Go** (98% certainty) | **Existing: Go** (98% certainty) |
| Blokus Duo as "Patchwork Feud" | **Existing: Blokus Duo** (97% certainty) | **Existing: Blokus Duo** (97% certainty) |
| Marches | **New** (75% certainty; closest: Lines of Action) | **New** (75% certainty; closest: Lielow) |

The ten runs cost about $1.02 at list prices. The chess run with web search answered without searching.

An eleventh run happened by accident: the Marches memory run was started a second time and overwrote the first
run's result file. The first result was rebuilt from its session transcript (the file says so), and the second
is kept as `results/marches.memory.opus.run2.json`. It gave the same verdict and certainty (**New**, 75%) and
named Game of the Amazons as closest, which the first run had listed second. `run.sh` now refuses to overwrite
a result.

## The closest games found

- **Lines of Action:** <https://en.wikipedia.org/wiki/Lines_of_Action>. Shares the march of an exact distance in
  eight directions and capture by landing. The distance there is the number of pieces on the line of movement,
  pieces jump over friends, there are no walls, and the game is won by connecting all your pieces.
- **Lielow:** <https://www.iggamecenter.com/it/rules/lielow>. Shares the move of exactly the piece's number.
  The number there goes up with each move, pieces jump, there are no walls, and the game is won by capturing a
  king.

## Review (John, 2026-11-24)

John read both rule sets at the links above and judged that both are different games from Marches. His
conclusion: if these are the closest games the search could find, then (1) they are obscure enough that this
is fine, and (2) they are different games. The novelty claim stands.

## Limits

- One run per cell, one model.
- A search can miss a small or poorly documented game.
- "New" here means no known game is close enough for its programs or strategy to carry over. Every part of
  Marches (exact-distance moves, capture by landing, pieces that become blockers) appears in some other game.
