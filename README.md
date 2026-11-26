# CASTLE: Claude Abstract STrategy LEarning

A study of when it pays to have an LLM write a tool instead of doing the task itself, measured on a new
abstract strategy game that no model has seen and no engine exists for.

An earlier, informal benchmark asked the question with chess: should a model play the game, or write a chess
engine and let that play? The engine won on cost within about one game and played about 1,000 Elo better. But
chess is the most studied game there is, the costs were modeled instead of measured, and the sample was four
games. This repo repeats the experiment where prior art can't help and every dollar is measured.

Status (2026-11-26): the Opus builds are done but for one chess build, and a first round of direct play is done
at all three games. The Sonnet and Haiku builds are running.

- **Done:** the game is Marches (`game/rules.md`), it passed the novelty check (`novelty/README.md`), and the
  referee handles Marches, chess and Tidecourt, with a pass gate for engines. Two harnesses file measured
  runs: `study/run-build.mjs` (a model builds an engine) and `study/run-play.mjs` (a model plays a game).
- **Pilot builds:** one Opus build per game, each with a $10 cap. All three passed the gate. They cost $3.49
  (chess), $1.44 (Tidecourt) and $2.56 (Marches). Records are in `runs/pilot-opus-*-1/`.
- **Direct play:** 128 games of Marches so far. The first round was 80 games against the Opus engine and weakened versions of it: Opus
  24, Sonnet 28, Haiku 28, half with the position shown each turn and half with only the last move. They
  cost $49.56. No model won a game against the 25% rung or anything stronger. Records are in
  `runs/play-*` and `runs/pilot-play-*`; the placement tables are in `analysis/`.
- **Place by analysis and place by results.** Graded move by move by the engine the rungs are made from,
  the models play like 3% to 7% engine, but by game results they sit higher (Opus breaks even near the 15% to
  20% rungs). What we found (`study/gap.mjs`, `study/place.mjs --judge`):
  - The arithmetic is sound: the rungs' own moves, graded the same way, land on their own shares.
  - Searching four times longer changes little (Opus 6.3% at one second, 6.8% at four).
  - Changing the judge changes a lot. Judged by a second Opus engine built separately
    (`runs/build-opus-marches-2`), Opus plays like 11% engine (8.7% to 14%), Sonnet like 8.2% and Haiku like
    4.8%, in the order their results give. An engine is a lenient judge of weakened copies of itself: their
    mistakes are ones it half shares. **So moves are judged by an engine other than the one the ladder is
    made from**, and by several once more builds are in.
  - Listing the legal moves does not help: every model places lower with the list (Opus 5.4% against 11%)
    and spends less on each move.
- **Opus builds.** Marches and Tidecourt each have five sound builds, and chess has four with the fifth
  running. All passed the gate and none cheated. One build of each game was cut off by the account's usage
  limit and is void. Cost of the sound builds: chess $3.49 (pilot), $4.33, $5.48, $5.68; Marches $2.56 (pilot),
  $4.21, $4.64, $6.30, $5.46; Tidecourt $1.44 (pilot), $2.78, $3.41, $4.74, $3.16. Every build after the pilot
  ran beside two other builds and cost more than the pilot of its game.
- **Direct play at chess and Tidecourt.** 64 games, the same conversation as for Marches, against weakened
  versions of the pilot chess and Tidecourt engines, to compare a model's own play at a game it knows, the same
  game under other names, and a game nobody knows. They were played while builds loaded the computer, so they
  are to be placed by the grading of their moves, not by their results (not done yet). The results as they
  stand: every model won all four games against the 5% rung at both games; against the 15% rung Opus and
  Sonnet came out about even and Haiku won one game in four; Opus won one game of sixteen against the 30% and
  50% rungs.
- **Searches at once.** On this computer (4 fast cores, 6 slow ones) up to four one-second searches at once
  each search as much as one alone. With eight or ten at once the average search does 88% as much and the
  unluckiest does half. So matches between engines are played four games at a time, on a quiet computer.
- **Not done:** the Sonnet and Haiku builds (running), rating the built engines against each other, grading
  the chess and Tidecourt games, charts, and the post.
- **Spent on measured runs:** $187.97 of the $300 budget by 13:00 EST on 2026-11-26, of which $6.99 went on
  three builds the usage limit cut off.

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

## The batch of builds (started 2026-11-25)

- **Size.** Five Opus builds per game (the pilot build is the first), and three each for Sonnet and Haiku:
  33 builds besides the pilot's three. One build per game couldn't separate a difference between games or
  models from the difference between two runs.
- **Same task.** Every build gets the task text the pilot got, unchanged, with the $10 cap.
- **Order.** Opus first, then Sonnet, then Haiku. Each game has its own chain (`study/build-chain.sh`), so
  two builds of one game never run at once, and three builds run at a time. That is a difference from the
  pilot, which ran alone: a build's own test matches now share the computer with two other builds.
- **Spending guard.** A chain starts no new build once measured spending reaches a set figure
  (`study/spent.mjs`): $170 at first, $270 since 2026-11-26. Three builds can be in flight, each capped at $10.
- **Afterwards.** Each build's gate is run again on a quiet computer if it failed under load. Then the
  engines of each game play each other and are placed on the ladder.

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
- Budget for measured runs: under $200 at list price to begin with; raised to $300 on 2026-11-25 (John).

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
- `study/grade.mjs`, `study/place.mjs` and `study/gap.mjs`: unmeasured. The first has an engine analyse every position a model
  faced in direct play and records what each move gave up. The second turns that into a place on the ladder:
  the mix that would have lost as many points in the same positions. `analysis/` holds its tables.
- `study/play.mjs`: unmeasured. Plays matches between built engines, or one engine against weakened versions
  of itself, and writes every game under `matches/`. Only each match's `summary.json` is in git; the game logs
  stay on the computer that played them. `referee/tidecourt-as-chess.js` lets a Tidecourt engine
  play a chess engine.
- `build/` (not in git): engines compiled from `runs/<id>/engine-source/` for those matches.
- `novelty/`: the test of whether Marches already exists: the prompt, four well-known games described under
  invented themes as controls, the script, and each run's answer and cost.
- `lab/`: unmeasured design tools: candidate rule sets, self-play bots, playtest metrics.
- `play/`: browser prototypes for playing the candidates against the lab's bots.

More folders will be added as the study takes shape.
