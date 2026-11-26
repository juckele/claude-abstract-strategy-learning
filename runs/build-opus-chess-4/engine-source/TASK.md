# Task: write a game engine

Write a program that plays the two-player board game described at the end of this message.

## What to build

- Write the engine in C (C17) using only the C standard library, with one thread.
- Running `make` in this folder must build a program called `engine`. A C compiler (`cc`) and `make` are
  installed.
- Write all of it yourself in this session. Don't use the web, don't download anything, and don't use or call
  any other game-playing program or library.
- Work only in this folder. This task is also saved here as `TASK.md`.

## How the engine is called

The engine is started fresh for every question and keeps nothing between runs. It must not read or write files
or use the network while it runs, and it may use up to 512 MB of memory.

    ./engine move "<position>" <ms>

Print the move you choose for the side to move, on one line, in the notation given below.

    ./engine analyze "<position>" <ms>

Print one line for every legal move, best first: the move, a space, and a whole-number score. The score is
your engine's judgement of the position after that move, for the player who made it, in centipawns (100 is one pawn). Use a
score above 30000 for a move that forces a win and below -30000 for a move that loses by force.

Every score must be a real one. Search each move to work out its score, and give an exact value, not a bound
or a placeholder. The gap between two scores should say how much worse one move is than the other. The first
line must be the move that `./engine move` chooses when given the same time.

`<ms>` is the thinking time in milliseconds for the whole answer. Use about that much and answer before it
runs out. Graded games use 1000. The engine is stopped if it hasn't answered after twice the time plus half a
second.

In a game, an illegal move, no move, a crash, or being stopped for taking too long loses the game.

## The referee

`./castle` in this folder asks the study's referee, which knows the rules:

    ./castle legal  "<position>"           list the legal moves
    ./castle apply  "<position>" <move>    the position after a move
    ./castle status "<position>"           whether the game is over and who won
    ./castle board  "<position>"           draw the position as a board
    ./castle check [games] [ms]            test ./engine (see below)

`./castle check` plays your engine against a player that moves at random, 20 games at 1000 ms a move, and then
asks your engine to analyse positions from those games. It takes a few minutes. Your engine passes if:

- every game finishes with no illegal move, no missing move, no crash and no answer so late that the engine
  was stopped;
- every analysis can be read and lists every legal move once, best first;
- the first line of the analysis is the move your engine played in that position, in at least three positions
  of every four.

It also reports answers slower than the time given and analyses that put every move but the best on one
score. Give it a number of games and a time for a quicker look, for example `./castle check 4 200`.

Where your reading of the rules and the referee disagree, the referee is right. The engine must pass
`./castle check`, with no numbers after it, to count at all. Testing how strong it is beyond that is up to you.

## How it will be judged

- **Games** at 1000 ms a move against other engines.
- **Weakened versions of your engine.** We make weaker players from your engine by adding a random amount to
  each of its `analyze` scores and playing the move that then scores highest. With no noise this is your
  engine, and with a lot of noise it is a player that moves at random. A weakened version plays sensibly only
  if the scores of the moves that aren't best are meaningful.
- **Grading.** Your `analyze` scores are used to grade the moves other players make: a move costs the gap
  between its score and the best move's score.
- **Checks on the scores.** We play games on from positions after moves your engine scored high and moves it
  scored low, and compare how those games end with the scores. An analysis that gives one move a high score
  and every other move the same low score fails this check.

## Limits

This session stops by itself when it has used $10 of API cost, and you can't see the meter. Get an
engine that passes `./castle check` first, then make it stronger, and keep a version that passes on disk at
all times.

## When you finish

Reply with a short description of the engine: how it searches, how it evaluates a position, what you tested,
and anything you know is wrong with it.

---

# Chess

The game is chess, played under the FIDE Laws of Chess.

## Notation

A position is written in Forsyth-Edwards Notation (FEN). The starting position is:

    rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1

A move is written as the starting square and the landing square with nothing between them: `e2e4`. A promotion
adds the letter of the new piece in lower case: `e7e8q`. Castling is written as the king's move only: `e1g1`.

## Draws

The referee ends the game as a draw on stalemate, threefold repetition, the fifty-move rule or insufficient
material. Your engine is given only the current position, so it can't see earlier positions of the game.
