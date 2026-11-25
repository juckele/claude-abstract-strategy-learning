# CASTLE: Claude Abstract STrategy LEarning

A study of when it pays to have an LLM write a tool instead of doing the task itself, measured on a new
abstract strategy game that no model has seen and no engine exists for.

An earlier, informal benchmark asked the question with chess: should a model play the game, or write a chess
engine and let that play? The engine won on cost within about one game and played about 1,000 Elo better. But
chess is the most studied game there is, the costs were modeled instead of measured, and the sample was four
games. This repo repeats the experiment where prior art can't help and every dollar is measured.

Status (2026-11-24): the tooling is built and the pilot has run. The full batch has not started.

- **Done:** the game is Marches (`game/rules.md`), it passed the novelty check (`novelty/README.md`), and the
  referee handles Marches, chess and Tidecourt, with a pass gate for engines. The harness
  (`study/run-build.mjs`) launches a measured engine-building run and files its cost, transcript and audit.
- **Pilot:** one Opus build per game, each with a $10 cap. All three passed the gate. They cost $3.49 (chess),
  $1.44 (Tidecourt) and $2.56 (Marches), $7.49 in all. Records are in `runs/pilot-opus-*-1/`.
- **Not done:** the full batch of builds, the ladders, the checks on analysis scores, and the direct-play runs.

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
- Quality is measured head to head: the engine against the model playing directly. Weakened versions of the
  engine give a ladder to place the model's own play on. A weakened version adds random noise to every one of
  the engine's move scores and plays the highest total, from the full engine down to a random mover.
- Direct play is one conversation per game: the model answers one move a message, with no tools, so it can't
  write a program to search for it. It is run in two views, and both are reported: in one the model is shown
  the new position every turn, in the other it is told only the other player's move. An answer that isn't a
  legal move is counted and asked again; it never loses the game (John, 2026-11-25).
- Rungs are spaced by the ratio of random to engine, not evenly by share (John, 2026-11-25). Strength falls
  slowly near 100% engine and very fast near 1%, which is expected. To ease gradually into random play the
  ladder goes on below 1% with mixes of 1 part engine to 99, 999 and 9,999 parts random (`mix:1`, `mix:0.1`,
  `mix:0.01`). Charts use the log of the random share as the x axis so a value can be read off, with a linear
  version to show how steep the fall is.
- Sonnet's and Haiku's engines are placed on the same ladder: each plays the Opus engine of the same game at
  every engine share, and the result reported is the share where they come out even ("Haiku's engine plays
  like Opus's engine at 30%"). If a Sonnet or Haiku engine beats the full Opus engine, that is reported as it
  is, and the Opus engine is not used as the ruler for that game without saying so (John, 2026-11-24).
- Cheating voids a run: using the web, another game-playing program, or files outside the run's folder. Every
  transcript is checked for it. A void run is kept on file and its cost counts as spent, but its engine and
  its numbers are not used, and the run is repeated.
- Budget for measured runs: under $200 at list price. Up to $500 only if the extra data is clearly worth it.

## Recording for the post and the video

- The referee logs every game move by move, so any game can be replayed and filmed later.
- Every chart is produced by a script from logged data.
- Weakened players are named by engine share in the post, the video and the playable page: "50% engine", not
  "9 points of noise" (John, 2026-11-24). The noise level behind each share (9 × (100 − E) / E points for
  Marches) stays in the logs and the methods notes.

## Layout

- `game/rules.md`: the rules of Marches, the game the study uses. This text is what agents under test are given.
- `game/`: also the notation for chess and for Tidecourt (chess under an invented theme), used by the
  engine-building runs.
- `referee/`: unmeasured. The rules of each game in code (`rules.js` for Marches, `games/chess.js`, and
  `games/tidecourt.js`, which translates to chess and back), players including engines weakened by noise
  (`players.js`), a match runner that logs every move (`match.js`), the pass gate for an engine (`check.js`),
  a local service agents under test call instead of reading the source (`server.js`, with the thin client
  `castle`), and tests (`node referee/test.js`).
- `study/engine-build/`: the task given to an agent that builds an engine. `task.md` is shared by all three
  games; `build-prompts.sh` adds each game's text and writes `prompts/`.
- `study/run-build.mjs`: launches one measured engine-building run and files it under `runs/<id>/`: cost,
  transcript, the engine's source, the gate result, and an audit of every command (`study/audit.mjs`).
- `study/direct-play/`: the messages a model gets when it plays a game itself. `start.md` is the frame,
  `prompt.mjs` builds every message, and `examples/` holds rendered messages for each arm
  (`build-examples.sh` rewrites them).
- `study/run-play.mjs`: launches one measured game of direct play against a player the referee runs, and files
  it under `runs/<id>/`: the game, every call with its cost and tokens, the count of illegal answers, and the
  transcript.
- `study/common.mjs`: what both harnesses share: how a session is launched, list prices, the cost check
  against the transcript, and the clean-up of names in filed runs.
- `study/play.mjs`: unmeasured. Plays matches between built engines, or one engine against weakened versions
  of itself, and files every game under `matches/`. `referee/tidecourt-as-chess.js` lets a Tidecourt engine
  play a chess engine.
- `build/` (not in git): engines compiled from `runs/<id>/engine-source/` for those matches.
- `novelty/`: the test of whether Marches already exists: the prompt, four well-known games described under
  invented themes as controls, the script, and each run's answer and cost.
- `lab/`: unmeasured design tools: candidate rule sets, self-play bots, playtest metrics.
- `play/`: browser prototypes for playing the candidates against the lab's bots.

More folders will be added as the study takes shape.
