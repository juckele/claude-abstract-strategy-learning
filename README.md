# CASTLE: Claude Abstract STrategy LEarning

A study of when it pays to have an LLM write a tool instead of doing the task itself, measured on a new
abstract strategy game that no model has seen and no engine exists for.

An earlier, informal benchmark asked the question with chess: should a model play the game, or write a chess
engine and let that play? The engine won on cost within about one game and played about 1,000 Elo better. But
chess is the most studied game there is, the costs were modeled instead of measured, and the sample was four
games. This repo repeats the experiment where prior art can't help and every dollar is measured.

Status (2026-11-28, 05:35 EST): every build is done, the direct-play games are graded by four judges a game, the
built engines have played each other and the ladders, and the rungs, from the full engine down to the random
mover, have played each other for a strength scale. The headline: an engine that Sonnet or Haiku wrote
for $0.04 to $0.47 plays like 30% to 82% of an Opus engine, and the best model's own play is graded at about 18%.

- **Done:** the game is Marches (`game/rules.md`), it passed the novelty check (`novelty/README.md`), and the
  referee handles Marches, chess and Tidecourt, with a pass gate for engines. Two harnesses file measured
  runs: `study/run-build.mjs` (a model builds an engine) and `study/run-play.mjs` (a model plays a game).
- **Builds.** 33 sound builds: five by Opus and three each by Sonnet and Haiku, at each of the three games.
  All passed the gate and none cheated. Three more Opus builds, one per game, were cut off by the account's
  usage limit and are void ($6.99). `node study/engines.mjs` prints the tables below from the records.

  | Game | Opus (5 builds) | Sonnet (3) | Haiku (3) |
  |---|---|---|---|
  | Chess | $3.49 to $5.68 | $0.24 to $0.33, 2 to 3 min | $0.15 to $0.35, 12 to 21 min |
  | Tidecourt | $1.44 to $4.74 | $0.24 to $0.47, 3 to 13 min | $0.22 to $0.40, 13 to 27 min |
  | Marches | $2.56 to $6.30 | $0.11 to $0.15, 2 to 3 min | $0.04 to $0.25, 8 to 52 min |

  Sonnet writes the engine once and stops (4 to 14 calls). Haiku and Opus test versions against each other.
  An Opus build took from 38 minutes (the Tidecourt pilot) to six hours.
  Every Opus build after the pilot ran beside two other builds and cost more than the pilot of its game.
- **Direct play.** 224 games in one conversation each: 128 of Marches, 48 of chess and 48 of Tidecourt, against
  weakened versions ("rungs") of the pilot Opus engine of the game. Half show the position each turn and half
  only the last move; that makes no consistent difference. Records are in `runs/play-*` and
  `runs/pilot-play-*`. The first 32 games each of chess and Tidecourt were played while builds loaded the
  computer, so the rungs searched less than on a quiet computer and the results of those games are not used.
  The last 16 of each (a second game of every cell for Sonnet and Haiku) were played on a quiet computer.
- **Models are placed by the grading of their moves, not by results** (`study/grade.mjs`, `study/place.mjs`,
  tables in `analysis/`, `node study/judges.mjs by-model-list -undecided` for the table below). An engine
  analyses every position a model faced, and the model's average loss against the engine's best move is set
  against the same loss for the rungs. Two rules came out of checking it:
  - **The judge is not the ladder's engine.** An engine is a lenient judge of weakened copies of itself:
    their mistakes are ones it half shares. Each game is judged by the four Opus engines built separately
    from the pilot, and the figure quoted is their mean.
  - **Positions the judge has solved are left out** (`place.mjs --decided skip`, 15% to 27% of positions).
    An engine scores a proved win above 30000 and everything else in points, so in a won position every move
    but the proved one is charged a full-margin loss. One Marches judge did this in 243 positions and put
    Sonnet at 99% engine before the rule; with it the four judges agree.

  Engine share by the mean of four judges (lowest judge to highest), without the list of legal moves:

  | Game | Opus | Sonnet | Haiku |
  |---|---|---|---|
  | Chess | 17.6% (16.0 to 18.6) | 16.3% (15.1 to 18.1) | 7.0% (6.8 to 7.3) |
  | Tidecourt | 18.2% (17.6 to 19.4) | 10.4% (9.8 to 11.3) | 7.7% (7.2 to 8.7) |
  | Marches | 11.1% (9.1 to 12.4) | 7.3% (6.8 to 7.6) | 4.3% (3.9 to 4.8) |

  The range is between judges. Each judge's own 90% interval is wider: Sonnet at chess (16 games) is 13% to
  26% by one judge, so Opus and Sonnet are not told apart at chess. At Tidecourt they are: Sonnet's widest
  interval is 9% to 14% and Opus's narrowest 14% to 22%. Chess and Tidecourt rest on 16 games a model, Marches
  on 32 to 36. The one clear effect of the view is Haiku at chess: 10.6% told only the last move and 5.0%
  shown the position (8 games each). Given the list of legal moves at Marches every model places lower:
  Opus 6.2%, Sonnet 3.9%, Haiku 2.6%. The rungs' own moves, graded the same way, land near their own shares
  (chess 50, 30, 15, 5 come out 42, 36, 13, 5.8). Each game's ladder is made from its own pilot engine, so a
  share at one game is not the same strength as that share at another.
- **Sonnet's and Haiku's engines against the ladder** (`matches/batch/<game>-rungs/`). Each engine played the
  pilot Opus engine at full strength and at the 50% and 30% rungs (12 games each) and the 15% rung (4 games).
  The share at which each would come out even, by a straight line between the rungs either side:

  | Game | Sonnet's three | Haiku's three | Best score against the full Opus engine |
  |---|---|---|---|
  | Chess | 50%, 59%, 60% | 39%, 41%, 63% | 8% (two draws in twelve) |
  | Tidecourt | 43%, 69%, 82% | 36%, 38%, 39% | 33% (a win and six draws) |
  | Marches | 30%, 30%, 41% | 39%, 50%, 50% | 25% (three wins) |

  So the weakest of these engines plays at about the 30% rung and the strongest model playing directly is
  graded at 18%. None came out even with the full Opus engine. At Marches Haiku's engines did better than
  Sonnet's.
- **Opus engines against each other** (`matches/batch/<game>-opus/`, 16 games a pairing). Chess and Tidecourt
  builds differ a lot from run to run: overall scores run from 19% to 80% at chess and 31% to 81% at
  Tidecourt, and the best chess build beat the worst 91% to 9%. Marches builds are close: 44% to 58%. The
  pilot engines, which the ladders are made from, came fourth of five at chess, third equal at Tidecourt and first
  at Marches. No engine faulted in 480 games.
- **Searches at once.** On this computer (4 fast cores, 6 slow ones) up to four one-second searches at once
  each search as much as one alone. With eight or ten at once the average search does 88% as much and the
  unluckiest does half. So matches between engines and the grading run four at a time with no build or
  direct-play game running. Other programs were still busy at times: the load average was 4.5 to 7 (4 is the
  matches alone) for the last quarter of the Tidecourt league, the whole Marches league and about half of the
  second round of ladder games. Both engines in a game are slowed alike.
- **The rungs against each other** (`matches/batch/<game>-scale/`, 2026-11-27). For each game the pilot's
  engine at 100, 70, 50, 40, 30, 20, 15, 10, 7, 5, 3 and 2% played its neighbour (`chain`) and the rung two
  steps away (`skip-a`, `skip-b`), 16 games a pairing, 336 games a game, no faults. The load average when each
  set began was 1.5 to 10, and 21 when the last Tidecourt set (`skip-b`) began, so other programs were busy
  then.
- **The bottom of the ladder** (`matches/batch/<game>-scale/tail-*`, 2026-11-28). Three more rungs, 1%, 0.1%
  and 0% (the 0% rung is the random mover): 2% v 1%, 1% v 0.1% and 0.1% v 0% (`tail-chain`), 3% v 1% and
  1% v 0% (`tail-skip-a`), 2% v 0.1% (`tail-skip-b`), 16 games a pairing, 96 games a game, no faults. That
  makes fifteen rungs and 432 games between them at each game. The load average when each set began was 2.4
  to 7.5. Wins, draws and losses of the stronger rung:

  | | Chess | Tidecourt | Marches |
  |---|---|---|---|
  | 3% v 1% | 10-6-0 | 13-3-0 | 12-0-4 |
  | 2% v 1% | 9-5-2 | 9-4-3 | 9-0-7 |
  | 2% v 0.1% | 15-1-0 | 10-5-1 | 10-0-6 |
  | 1% v 0.1% | 8-7-1 | 8-8-0 | 9-0-7 |
  | 1% v 0% | 8-8-0 | 9-7-0 | 13-0-3 |
  | 0.1% v 0% | 2-13-1 | 1-13-2 | 9-0-7 |
- **A strength scale** (`node study/charts.mjs`, `analysis/strength.json`). One Bradley-Terry fit per game
  over all 832 games between engines (the rungs, Sonnet's and Haiku's engines against four rungs, the Opus
  league), in Elo-style points with the pilot's engine at zero and nothing outside to anchor it. A model
  playing the game itself is placed by turning its graded share into points along the line through the
  rungs. Points, with 5th to 95th percentile:

  | | Opus engines | Sonnet engines | Haiku engines | Opus playing | Sonnet playing | Haiku playing |
  |---|---|---|---|---|---|---|
  | Chess | -148 to +238 | -379 to -351 | -547 to -351 | -1068 (-1424 to -861) | -1113 (-1494 to -780) | -1853 (-2187 to -1633) |
  | Tidecourt | -47 to +259 | -458 to -130 | -607 to -566 | -1044 (-1338 to -778) | -1567 (-1869 to -1129) | -1794 (-2188 to -1383) |
  | Marches | -74 to 0 | -545 to -338 | -403 to -251 | -999 (-1333 to -773) | -1136 (-1414 to -950) | -1272 (-1615 to -1071) |

  At each game the weakest engine is 437 to 521 points above the strongest model, and the lowest end of any
  engine's interval is 78 to 136 points above the highest end of any model's. At Marches the fit put the 3%
  rung 16 points below the 2% rung (the 2% rung won that match 10 to 6), so the line treats the two as one
  level. At chess and Tidecourt most pairings two steps apart from 70% down to 7% were 16 to 0, so that
  stretch of those ladders rests on the neighbouring pairings and on the one drawn game added to each pairing.

  The bottom three rungs, with the same intervals:

  | | 1% | 0.1% | 0% (random mover) |
  |---|---|---|---|
  | Chess | -2546 (-2783 to -2409) | -2733 (-2985 to -2586) | -2740 (-2973 to -2608) |
  | Tidecourt | -2684 (-2910 to -2566) | -2848 (-3097 to -2722) | -2854 (-3097 to -2734) |
  | Marches | -1471 (-1723 to -1321) | -1522 (-1783 to -1365) | -1625 (-1905 to -1474) |

  At chess and Tidecourt the 0.1% rung and the random mover are the same strength: 13 of their 16 games were
  drawn at each game, since neither can force a mate. At Marches there are no draws and the bottom of the
  ladder is nearly flat: the random mover is about 240 points below the 2% rung, and it still won 3 of 16
  from the 1% rung and 7 of 16 from the 0.1% rung. Haiku playing Marches itself is about 350 points above the
  random mover and Opus about 625. At chess the models are about 890 (Haiku) to 1,670 (Opus) above it. The
  charts draw the 0% rung at the left edge, past a break in the logarithmic axis.
- **Charts** (`analysis/charts/`): for each game the ladder with the models and engines on it, and cost
  against strength; the judges side by side; the three boards.
- **Not done:** the post and the video. The playable Marches page is built in the site's repo. Open: three
  fixes to the task text that wait for review.
- **Spent on measured runs:** $216.14 of the $300 budget. Direct play: Marches $76.70, Tidecourt $37.24,
  chess $27.84. Builds, the three void ones included: chess $30.04, Marches $25.49, Tidecourt $18.82. The
  matches and the grading cost nothing.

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

## The batch of builds (2026-11-25 to 2026-11-26, finished)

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
- `study/engines.mjs`, `study/judges.mjs` and `study/judge-agree.mjs`: unmeasured, read only. The first prints
  what each build cost, how Sonnet's and Haiku's engines did against the ladder and the leagues of the Opus
  engines. The second sets each judge's placement of the models side by side. The third shows how far each
  judge disagrees with the ladder's engine.
- `study/charts.mjs`: unmeasured, read only. Fits the strength scale from every match between engines and
  writes `analysis/strength.json` and the charts in `analysis/charts/`.
- `build/` (not in git): engines compiled from `runs/<id>/engine-source/` for those matches.
- `novelty/`: the test of whether Marches already exists: the prompt, four well-known games described under
  invented themes as controls, the script, and each run's answer and cost.
- `lab/`: unmeasured design tools: candidate rule sets, self-play bots, playtest metrics.
- `play/`: browser prototypes for playing the candidates against the lab's bots.

More folders will be added as the study takes shape.

## License

MIT. See [LICENSE](LICENSE).
