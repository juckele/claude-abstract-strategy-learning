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
your engine's judgement of the position after that move, for the player who made it, in points: your estimate of the final score difference, the total of the player who made the move minus the other player's total. Use a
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

# Marches

Marches is a game for two players, Blue and Red, on a 9×9 board. Troops march a shrinking distance and then turn
into walls. The player whose walls stand furthest forward wins.

## Board and setup

The board has 9 columns, named a to i, and 9 rows, numbered 1 to 9. A cell is named by its column and row, for
example e5. Rows 1 and 2 are Blue's home rows; rows 8 and 9 are Red's.

Each player starts with 18 troops, one on every cell of their two home rows. Every troop carries a number, its
marches left. All troops start at 4.

## Turns

Blue moves first, and the players then take turns. On your turn you must do exactly one of these with one of
your troops:

- **March.** Move the troop in a straight line, in any of the eight directions (along a row, along a column, or
  along a diagonal), exactly as many cells as its number: not fewer and not more. Every cell it passes over must
  be empty; troops and walls of either colour block the way. The cell it lands on must be on the board and must
  be either empty or occupied by an enemy troop. An enemy troop on the landing cell is captured and removed from
  the game. After the march the troop's number drops by 1. If the number is now 0, the troop becomes a wall on
  the cell where it landed.
- **Build.** Turn the troop into a wall on the cell where it stands.

A wall belongs to the player whose troop became it. Walls never move, can't be captured, can't be landed on, and
block every march.

A player who has a troop must march or build; building is always possible, so there is always a legal move. A
player who has no troops left passes, and passing is allowed only then.

## End of the game and scoring

The game ends when neither player has a troop on the board.

Each wall scores for its owner the number of its row, counted from the owner's own edge of the board. A Blue
wall on row r scores r. A Red wall on row r scores 10 − r. So a wall on your first home row scores 1 and a wall
on the enemy's back row scores 9. Captured troops score nothing.

The player with the higher total wins. If the totals are equal, Red wins. There are no draws.

Every game ends: a troop makes at most four marches, so a game lasts at most 288 turns, passes included.

## Notation

A march is written as the starting cell, a hyphen and the landing cell: `e2-e6`. The same form is used whether
or not the march captures. A build is written as the cell and a hash: `e2#`. A pass is written `pass`.

A position is written as the nine rows from row 9 down to row 1, separated by `/`, then a space and the side to
move (`B` or `R`). Each row is nine characters, for columns a to i:

- `.` is an empty cell.
- `A`, `B`, `C`, `D` are Blue troops with 1, 2, 3, 4 marches left. `W` is a Blue wall.
- `a`, `b`, `c`, `d` are Red troops with 1, 2, 3, 4 marches left. `w` is a Red wall.

The starting position is:

    ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B

A position can also be drawn as a board, with row 9 at the top and the same characters:

    9  d d d d d d d d d
    8  d d d d d d d d d
    7  . . . . . . . . .
    6  . . . . . . . . .
    5  . . . . . . . . .
    4  . . . . . . . . .
    3  . . . . . . . . .
    2  D D D D D D D D D
    1  D D D D D D D D D
       a b c d e f g h i
