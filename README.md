# CASTLE: Claude Abstract STrategy LEarning

A study of when it pays to have an LLM write a tool instead of doing the task itself, measured on a new
abstract strategy game that no model has seen and no engine exists for.

An earlier, informal benchmark asked the question with chess: should a model play the game, or write a chess
engine and let that play? The engine won on cost within about one game and played about 1,000 Elo better. But
chess is the most studied game there is, the costs were modeled instead of measured, and the sample was four
games. This repo repeats the experiment where prior art can't help and every dollar is measured.

Status (2026-11-23): planning. The game isn't designed yet.

## The claim under test

Having an LLM write a tool pays off in two separate ways:

1. **Quality.** The tool does the task better than the model does it directly.
2. **Cost.** Once the loop runs outside the model, each further run costs nothing.

## Plan

1. **Design the game.** Two players, perfect information, no randomness, no draws. The board prints as text,
   a game lasts 30 to 60 moves, and movement can be blocked, so illegal moves are possible. The rules fit in
   one prompt. A person should enjoy playing it. Candidate rules are playtested by self-play in `lab/`
   before one is chosen.
2. **Check that it's new.** Describe the game to a fresh agent and ask it to find existing rules or engines
   that are close. Controls: chess, xiangqi, Go and Blokus Duo, each described with invented names and
   theming. The controls should be recognized. The new game should not.
3. **Reskinned chess.** Does "write a chess engine" produce a better engine than the same request with chess
   described from scratch under invented names? This measures how much recalled prior art is worth.
4. **Main study.** On the new game, compare a model playing directly against a model writing an engine:
   - direct play, one model call per move
   - direct play with a legal-move list
   - an engine the model wrote, called once per move
   - the engine plus a harness that plays whole games with no model in the loop
5. **Publish.** A blog post, a video with the same script, and a page where you can play the game against
   the engine.

## Measurement rules

- Every measured run is a Claude Opus, Sonnet or Haiku agent, so its transcript prices exactly at API list
  prices on the day of the run. Opus is the main subject. Sonnet and Haiku are comparisons.
- Unmeasured work (game design, the referee, analysis, charts) is kept apart and labelled as such.
- Measured agents get the rules as text and a referee they can call. They don't see the referee's source,
  the design lab, or each other's work.
- Quality is measured head to head: the engine against the model playing directly. The engine mixed with
  random moves at known ratios gives a ladder to place the model's own play on.
- Budget for measured runs: under $200 at list price. Up to $500 only if the extra data is clearly worth it.

## Recording for the post and the video

- The referee logs every game move by move, so any game can be replayed and filmed later.
- Every chart is produced by a script from logged data.

## Layout

- `lab/`: unmeasured design tools: candidate rule sets, self-play bots, playtest metrics.

More folders will be added as the study takes shape.
