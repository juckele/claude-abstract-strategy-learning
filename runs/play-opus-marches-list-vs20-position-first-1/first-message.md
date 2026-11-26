# A game

You are going to play one whole game of the two-player board game described below, in this conversation. You
are Blue.

Each time it is your turn, a message gives you the other player's move, the position and your legal moves. Choose your move. You have no tools, so work it out yourself. Take as much thought as you want.

End every reply with one line in this form, with the move written in the notation the rules give:

    move: <your move>

Your move must be one of the legal moves listed. If it isn't, you will be told and asked again.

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

## The game starts

You move first. The position:

    ddddddddd/ddddddddd/........./........./........./........./........./DDDDDDDDD/DDDDDDDDD B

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

Legal moves:

    a1# a2# a2-a6 a2-e6 b1# b2# b2-b6 b2-f6 c1# c2# c2-c6 c2-g6 d1# d2# d2-d6 d2-h6 e1# e2# e2-a6 e2-e6 e2-i6 f1# f2# f2-b6 f2-f6 g1# g2# g2-c6 g2-g6 h1# h2# h2-d6 h2-h6 i1# i2# i2-e6 i2-i6

Your move.
